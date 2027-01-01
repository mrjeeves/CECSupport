static int refused=0;
static LRESULT CALLBACK veto(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR){
    if(m==WM_CLOSE){
        if(get(h,L"CEC.Test.Tray"))put(h,trayAccepted,1);
        ++refused;return 0;
    }
    return DefSubclassProc(h,m,w,l);
}
static Dock* vetoHost(int i,UINT_PTR domain){
    HWND h=CreateWindowExW(0,L"STATIC",products[i].title,WS_OVERLAPPEDWINDOW,0,0,1000,640,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    auto d=std::make_unique<Dock>();
    if(!h||!SetWindowSubclass(h,hostFrame,99,0)||!SetWindowSubclass(h,veto,98,0)||!d->attach(h,products[i].id,domain)||!CecMarketplaceAttach(h))return nullptr;
    return d.release();
}
static bool clickRow(Dock* d,HWND h){
    for(int i=0;i<int(d->rows.size());++i)if(d->rows[i].root==h){
        if(d->beginPress(entry+i,{}))return false;
        d->finish(false,{},entry+i);
        return true;
    }
    return false;
}
static int edgeCases(){
    auto domain=GetTickCount64()*100000+GetCurrentProcessId()+8000;
    int bugs=0;
    for(int mode:{0,1,2}){
        for(int which=0;which<9;which++){
            ++domain;
            auto a=which==0?vetoHost(0,domain):host(0,domain);
            auto b=(which==1||which==7)?vetoHost(1,domain):host(1,domain);
            CHECK(a&&b&&a->hiddenTest&&b->hiddenTest);
            a->configure(mode);a->join(b->root);pump();
            auto ha=a->root,hb=b->root;
            CHECK(!get(ha,parked)&&get(hb,parked)&&a->shared()&&!IsWindowVisible(ha)&&!IsWindowVisible(hb));
            if(which<2){
                int old=refused;
                SendMessageW(ha,WM_CLOSE,0,0);pump();
                CHECK(refused==old+1&&IsWindow(hb));
                b->reconcile();pump();
                bool ok=which==0?(IsWindow(ha)&&b->same(ha)&&!get(ha,parked)):(b->member(hb)&&!b->restoring&&!get(hb,parked));
                printf("mode=%d %s close veto initiatorAlive=%d vetoHostRegistered=%d restoring=%d %s\n",mode,which?"parked":"active",IsWindow(ha),b->member(hb),b->restoring,ok?"PASS":"FAIL");
                bugs+=!ok;
            }else if(which==2){
                CHECK(clickRow(a,hb));CHECK(clickRow(a,ha));pump();
                bool ok=!get(ha,parked)&&get(hb,parked);
                printf("mode=%d rapid A->B->A before dispatch selected=%s %s\n",mode,get(ha,parked)?"B":"A",ok?"PASS":"FAIL");
                bugs+=!ok;
            }else if(which==3){
                auto& t=static_cast<Tray&>(*a->tray);
                a->click(handle);CHECK(t.open&&t.canInstall(2));
                t.active=2;t.rows[2].state=State::setup;
                CecDockUpdate(hb,restarting);DestroyWindow(hb);pump();
                CHECK(a->slot.id==products[1].id);
                t.finish(State::installed);pump();
                int immediate=t.opening;
                b=host(1,domain);CHECK(b&&CecDockResuming(b->root));hb=b->root;
                CecDockReady(hb);pump();
                CHECK(!a->slot.id&&a->same(hb));
                SendMessageW(a->bar,WM_TIMER,health,0);pump();
                bool ok=immediate<0&&t.opening==2&&t.pendingSetup<0;
                auto added=host(2,domain);CHECK(added);pump();t.awaitWindow();pump();
                CHECK(added->same(ha)&&!get(added->root,parked));
                t.pendingLaunches();CHECK(t.opening<0);
                DestroyWindow(added->root);pump();
                printf("mode=%d setup completed during peer restart openingIndex=%d afterReady=%d stateInstalled=%d %s\n",mode,immediate,t.opening,t.rows[2].state==State::installed,ok?"PASS":"FAIL");
                bugs+=!ok;
            }else if(which==4){
                auto& t=static_cast<Tray&>(*a->tray);
                a->click(handle);CHECK(t.open&&t.canInstall(2));
                t.active=2;t.rows[2].state=State::setup;
                t.finish(State::installed);pump();
                bool ok=t.opening==2;
                printf("mode=%d setup without peer restart openingIndex=%d %s\n",mode,t.opening,ok?"PASS":"FAIL");
                bugs+=!ok;
            }else if(which==5){
                SendMessageW(ha,WM_CLOSE,0,0);
                CHECK(!IsWindow(ha)&&IsWindow(hb)&&get(hb,dismissing));
                a=host(0,domain);CHECK(a);ha=a->root;
                auto& t=static_cast<Tray&>(*a->tray);
                pump();
                t.openGroup();pump();
                bool planned=std::count(t.testReopen.begin(),t.testReopen.end(),products[1].id)==1;
                bool ok=planned||(IsWindow(hb)&&a->same(hb));
                printf("mode=%d reopen before parked peer dispatches close livePeer=%d planned=%d %s\n",mode,IsWindow(hb),planned,ok?"PASS":"FAIL");
                bugs+=!ok;
            }else if(which==7){
                put(hb,L"CEC.Test.Tray",1);
                SendMessageW(ha,WM_CLOSE,0,0);pump();
                CHECK(IsWindow(hb)&&!b->member(hb)&&b->restoring&&!get(hb,trayAccepted));
                b->restore();pump();CHECK(b->member(hb)&&!b->restoring);
                printf("mode=%d parked close-to-tray acknowledged and restored PASS\n",mode);
            }else if(which==8){
                auto& t=static_cast<Tray&>(*a->tray);
                a->click(handle);CHECK(t.open&&t.canInstall(2));
                t.active=2;t.setupGroup=get(ha,group);t.rows[2].state=State::setup;
                a->leave();pump();t.finish(State::installed);pump();
                CHECK(t.pendingSetup<0&&t.opening<0);
                printf("mode=%d changed group discarded pending launch PASS\n",mode);
            }else{
                CHECK(clickRow(a,hb));pump();CHECK(clickRow(b,ha));pump();
                bool ok=!get(ha,parked)&&get(hb,parked);
                printf("mode=%d A->B->A with dispatch selected=%s %s\n",mode,get(ha,parked)?"B":"A",ok?"PASS":"FAIL");
                bugs+=!ok;
            }
            if(IsWindow(ha))DestroyWindow(ha);
            if(IsWindow(hb))DestroyWindow(hb);pump();
        }
    }
    printf("Fixture checks complete. %d deviations\n",bugs);return bugs?2:0;
}

