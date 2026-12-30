// Exercise notifications arriving between the two windows' UI threads.
// Render just the SDK's own placeholder. No screen or app content is read.
static std::vector<DWORD> coverPixels(HWND h,DWORD fill){
    RECT r{};
    if(!GetClientRect(h,&r)||r.right<=0||r.bottom<=0)return {};
    HDC dc=CreateCompatibleDC(nullptr);
    if(!dc)return {};
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),r.right,-r.bottom,1,32,BI_RGB};
    void* bits=nullptr;
    auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!bitmap){DeleteDC(dc);return {};}
    auto old=SelectObject(dc,bitmap);
    auto first=static_cast<DWORD*>(bits),last=first+size_t(r.right)*r.bottom;
    std::fill(first,last,fill);
    SendMessageW(h,WM_PRINTCLIENT,(WPARAM)dc,PRF_CLIENT);
    GdiFlush();
    std::vector<DWORD> pixels(first,last);
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
    return pixels;
}
struct FrameProbe {
    Dock* keeper;
    HWND surface;
    RECT outer,body;
    int duringLayout=0;
    bool intact=true;
    bool selectKeeper=false;
    bool holdsFrame(){
        auto& d=*keeper;
        RECT r=Dock::box(d.root),c=Dock::box(surface);
        MapWindowPoints(nullptr,d.root,reinterpret_cast<POINT*>(&c),2);
        return !IsWindowVisible(d.root)&&!get(d.root,parked)&&d.groupedFrame&&
            d.hasNavigation(d.root)&&d.showingSlot()&&d.cover==surface&&
            (GetWindowLongW(surface,GWL_STYLE)&WS_VISIBLE)&&EqualRect(&r,&outer)&&
            EqualRect(&d.body,&body)&&EqualRect(&c,&body);
    }
};
static LRESULT CALLBACK duringReturn(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data){
    auto& p=*reinterpret_cast<FrameProbe*>(data);
    if(msg==layout&&!p.duringLayout++){
        p.keeper->reconcile();
        p.intact=p.holdsFrame();
        if(p.selectKeeper)p.intact&=clickRow(p.keeper,p.keeper->root);
    }
    return DefSubclassProc(h,msg,w,l);
}
static int frameHandoff(){
    int failures=0;
    auto domain=GetTickCount64()*100000+GetCurrentProcessId()+12000;
    for(int mode:{0,1,2})for(int i=0;i<count;++i)for(bool switchAway:{false,true}){
        ++domain;
        auto a=host(i,domain),b=host((i+1)%count,domain);
        CHECK(a&&b&&a->hiddenTest&&b->hiddenTest);
        a->configure(mode);a->join(b->root);pump();
        SetWindowPos(a->root,nullptr,17,21,1344,784,SWP_NOZORDER|SWP_NOACTIVATE);
        auto rect=Dock::box(a->root),body=a->body;
        CecDockUpdate(a->root,verifying);
        CHECK(a->covered()&&a->cover);
        auto original=coverPixels(a->cover,0x00ff00ff);
        CHECK(!original.empty()&&original.front()!=0x00ff00ff);
        CecDockUpdate(a->root,restarting);
        FrameProbe probe{b,b->cover,rect,body};
        probe.selectKeeper=switchAway;
        CHECK(probe.holdsFrame());
        // An old queued change may be processed before the sender exits.
        b->reconcile();
        bool beforeExit=probe.holdsFrame();
        DestroyWindow(a->root);pump();
        bool duringInstall=probe.holdsFrame();
        CHECK(original==coverPixels(b->cover,0x0000ff00));
        a=host(i,domain);CHECK(a&&CecDockResuming(a->root));
        CHECK(SetWindowSubclass(a->root,duringReturn,91,(DWORD_PTR)&probe));
        CecDockReady(a->root);
        RemoveWindowSubclass(a->root,duringReturn,91);
        pump();
        auto end=Dock::box(a->root);
        auto selected=switchAway?b:a;
        bool done=probe.duringLayout>0&&bool(get(b->root,parked))!=switchAway&&bool(get(a->root,parked))==switchAway&&
            !b->covered()&&!b->slot.id&&selected->hasNavigation(selected->root)&&
            EqualRect(&end,&rect)&&EqualRect(&a->body,&body)&&!IsWindowVisible(a->root);
        if(switchAway){
            done=done&&b->hasNavigation(b->root);
            // An inactive app's next restart must not cover or move the user.
            auto unchanged=[&](){
                auto r=Dock::box(b->root);
                return b->hasNavigation(b->root)&&!get(b->root,parked)&&!b->covered()&&
                    !(GetWindowLongW(b->cover,GWL_STYLE)&WS_VISIBLE)&&EqualRect(&rect,&r)&&EqualRect(&b->body,&body);
            };
            CecDockUpdate(a->root,verifying);pump();CHECK(unchanged());
            CecDockUpdate(a->root,restarting);b->reconcile();CHECK(unchanged());
            DestroyWindow(a->root);pump();CHECK(unchanged());
            a=host(i,domain);CHECK(a&&CecDockResuming(a->root)&&unchanged());
            CecDockReady(a->root);pump();CHECK(unchanged()&&!b->slot.id&&get(a->root,parked));
        }
        bool ok=beforeExit&&duringInstall&&probe.intact&&done;
        printf("%s mode=%d product=%lu switchAway=%d closing=%d installing=%d firstLayout=%d ready=%d\n",
            ok?"PASS":"FAIL",mode,a->appId,switchAway,beforeExit,duringInstall,probe.intact,done);
        failures+=!ok;
        DestroyWindow(a->root);DestroyWindow(b->root);pump();
    }
    return failures?1:0;
}
