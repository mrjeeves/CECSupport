// Replay the parked Studio close prompt while Video is reopening the group.
// All HWNDs belong to this test domain. Never run a product or show a dialog.
namespace drawer_test {
constexpr int video=3, studio=5, sound=2;
static bool press(Tray& t,int i){
    POINT p{t.dock.px(30),t.dock.px(t.topOf(i)+22)};
    if(t.hit(p)!=Tray::select+i)return false;
    t.beginPress(p);t.endPress(p,false);
    return true;
}
static void installed(Tray& t){
    if(!t.open)t.toggle();
    for(int i=0;i<count;++i)t.rows[i].state=State::installed;
    t.arrange();
}
struct DuringClose {
    UINT_PTR domain;
    Dock* opener=nullptr;
    bool duplicate=false,blocked=false,other=false;
};
static LRESULT CALLBACK modal(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data){
    if(msg!=WM_CLOSE)return DefSubclassProc(h,msg,w,l);
    auto& s=*reinterpret_cast<DuringClose*>(data);
    EnableWindow(h,FALSE);
    s.opener=host(video,s.domain);
    if(s.opener){
        auto& t=static_cast<Tray&>(*s.opener->tray);
        t.openGroup();
        s.duplicate=!t.testReopen.empty();
        installed(t);
        s.blocked=press(t,studio)&&t.opening<0&&!t.prepared&&!t.launchError.empty();
        s.other=press(t,sound)&&t.opening==sound;
    }
    EnableWindow(h,TRUE);
    return 0; // Cancel the close.
}
static int pending(){
    auto domain=fresh();
    auto a=host(video,domain);CHECK(a);
    auto& t=static_cast<Tray&>(*a->tray);
    installed(t);
    CHECK(press(t,studio)&&t.opening==studio&&t.prepared);
    auto deadline=t.deadline;
    press(t,studio);
    CHECK(t.deadline==deadline&&t.prepared);
    CHECK(press(t,sound)&&t.opening==sound&&t.prepared);
    Placement stale{};
    CHECK(!GetPrivateProfileStructW(L"Windows",L"8",&stale,sizeof stale,a->store.c_str()));
    CHECK(press(t,video)&&!t.open&&t.opening<0&&!t.prepared);
    CHECK(!GetPrivateProfileStructW(L"Windows",L"5",&stale,sizeof stale,a->store.c_str()));
    installed(t);
    CHECK(press(t,studio)&&t.opening==studio);
    t.deadline=0;t.awaitWindow();
    CHECK(t.opening<0&&!t.launchError.empty()&&press(t,sound)&&t.opening==sound);
    t.stopOpening(true);
    auto& watch=t.startups[studio];
    watch.process.h=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    watch.until=GetTickCount64()+30000;
    CHECK(watch.process.h&&t.starting(studio));
    CHECK(press(t,studio)&&press(t,sound)&&press(t,studio)&&t.starting(studio));
    CHECK(SetEvent(watch.process.h)&&!t.starting(studio)&&!watch.process.h);
    t.stopOpening(true);
    auto other=host(studio,domain);CHECK(other);
    EnableWindow(other->root,FALSE);
    CHECK(press(t,studio)&&t.opening<0&&!t.prepared&&!t.launchError.empty());
    EnableWindow(other->root,TRUE);
    auto peer=host(sound,domain);CHECK(peer);
    peer->join(other->root);pump();
    CHECK(get(other->root,parked)&&!a->same(other->root));
    installed(t);
    CHECK(press(t,studio)&&t.opening<0&&!t.prepared&&!t.launchError.empty());
    DestroyWindow(peer->root);DestroyWindow(other->root);pump();
    DestroyWindow(a->root);pump();
    puts("PASS pending launch, other rows, current app, repeated click, placement rollback, retry");
    return 0;
}
static int prompt(int mode){
    DuringClose s{fresh()};
    auto a=host(video,s.domain);
    auto h=CreateWindowExW(0,L"STATIC",L"Critical Studio",WS_OVERLAPPEDWINDOW,
        0,0,1180,810,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    CHECK(a&&h&&SetWindowSubclass(h,hostFrame,99,0)&&SetWindowSubclass(h,modal,98,(DWORD_PTR)&s));
    auto b=new Dock();
    CHECK(b->attach(h,8,s.domain)&&CecMarketplaceAttach(h));
    a->configure(mode);a->join(h);pump();
    CHECK(get(h,parked)&&!IsWindowVisible(h));
    SendMessageW(a->root,WM_CLOSE,0,0);pump();
    printf("mode=%d restore_duplicate=%d prompt_handled=%d other_row_accepted=%d\n",
        mode,s.duplicate,s.blocked,s.other);
    CHECK(s.opener&&!s.duplicate&&s.blocked&&s.other);
    CHECK(s.opener->same(h));
    CHECK(!get(h,closingDomain));
    CHECK(!get(s.opener->root,parked));
    CHECK(get(h,parked));
    auto& t=static_cast<Tray&>(*s.opener->tray);
    CHECK(t.opening==sound);
    installed(t);
    CHECK(press(t,studio));pump();
    CHECK(!get(h,parked)&&get(s.opener->root,parked)&&t.opening<0);
    DestroyWindow(h);DestroyWindow(s.opener->root);pump();
    return 0;
}
}
static int drawerLaunch(){
    CHECK(products[3].id==6&&products[5].id==8&&products[2].id==5);
    int failures=drawer_test::pending();
    for(int mode:{0,1,2,4,6})failures+=drawer_test::prompt(mode);
    return failures;
}
