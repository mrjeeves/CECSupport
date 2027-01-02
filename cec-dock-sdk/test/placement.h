// Native window placement on a private, never switched-to Windows desktop.
// No product executables, input events, foreground calls or user layout files.
static int checkMetrics(){
    for(UINT dpi:{96u,120u,144u,168u,192u}){
        CHECK(CecDockFooterHeightAtDpi(dpi)==int((38*dpi+48)/96));
        const int e=MulDiv(6,dpi,96);
        CHECK(Dock::resizeHit({e-1,90},1344,784,dpi)==HTLEFT);
        CHECK(!Dock::resizeHit({e,90},1344,784,dpi));
        CHECK(Dock::resizeHit({1344-e,784-e},1344,784,dpi)==HTBOTTOMRIGHT);
        for(RECT work:{RECT{-1920,-720,0,312},RECT{-1872,-720,0,360},RECT{-1920,-672,0,360},RECT{-1920,-720,-48,360}}){
            MONITORINFO mi{sizeof mi,{-1920,-720,0,360},work,0};
            MINMAXINFO mm{};mm.ptMinTrackSize={700,500};mm.ptMaxTrackSize={4000,4000};
            Dock::maximizeLimits(mm,mi);
            CHECK(mm.ptMaxPosition.x==work.left+1920&&mm.ptMaxPosition.y==work.top+720);
            CHECK(mm.ptMaxSize.x==work.right-work.left&&mm.ptMaxSize.y==work.bottom-work.top);
            CHECK(mm.ptMinTrackSize.x==700&&mm.ptMaxTrackSize.y==4000);
            RECT r=work;int margin=MulDiv(8,dpi,96);InflateRect(&r,margin,margin);
            CHECK(Dock::workClient(r,work)&&EqualRect(&r,&work));
            r.right-=400;RECT snap=r;
            CHECK(!Dock::workClient(r,work)&&EqualRect(&r,&snap));
        }
    }
    puts("PASS work-area offsets on all edges, negative monitor origin, restore and footer at 5 DPI settings");
    return 0;
}
static int checkResize(Dock* d){
    const auto r=d->body;
    const LONG x=r.right-1,y=r.bottom-1;
    struct Hit{POINT p;int edge;};
    const Hit probes[]={{{1,1},HTTOPLEFT},{{x/2,1},HTTOP},{{x,1},HTTOPRIGHT},
        {{1,y/2},HTLEFT},{{x,y/2},HTRIGHT},{{1,y},HTBOTTOMLEFT},{{x/2,y},HTBOTTOM},{{x,y},HTBOTTOMRIGHT}};
    for(auto probe:probes){
        auto p=probe.p;
        CHECK(ClientToScreen(d->root,&p));
        auto hit=SendMessageW(d->root,WM_NCHITTEST,0,MAKELPARAM(p.x,p.y));
        if(IsZoomed(d->root)){CHECK(hit<HTLEFT||hit>HTBOTTOMRIGHT);}
        else CHECK(hit==probe.edge);
    }
    return 0;
}
static int checkMaxClient(Dock* d){
    MONITORINFO mi{sizeof mi};
    CHECK(GetMonitorInfoW(MonitorFromWindow(d->root,MONITOR_DEFAULTTONEAREST),&mi));
    RECT client{},body{},bar=Dock::box(d->bar);
    CHECK(GetClientRect(d->root,&client)&&CecDockArea(d->root,&body));
    CHECK(body.right==client.right&&body.bottom==client.bottom);
    MapWindowPoints(d->root,nullptr,reinterpret_cast<POINT*>(&client),2);
    MapWindowPoints(d->root,nullptr,reinterpret_cast<POINT*>(&body),2);
    auto work=mi.rcWork;
    if(!EqualRect(&client,&work))fprintf(stderr,"id %lu client [%ld,%ld,%ld,%ld] work [%ld,%ld,%ld,%ld]\n",
        d->appId,client.left,client.top,client.right,client.bottom,work.left,work.top,work.right,work.bottom);
    CHECK(EqualRect(&client,&work));
    CHECK(bar.left==work.left&&bar.top==work.top);
    CHECK(body.right==work.right&&body.bottom==work.bottom);
    if(d->mixed()){
        CHECK(bar.right==work.right&&bar.bottom==work.bottom);
        CHECK(body.left==work.left+d->px(d->inset)&&body.top==work.top+d->px(48));
        HRGN clip=CreateRectRgn(0,0,0,0);
        CHECK(GetWindowRgn(d->bar,clip)==COMPLEXREGION);
        CHECK(PtInRegion(clip,10,90)&&PtInRegion(clip,400,12));
        CHECK(!PtInRegion(clip,d->body.left+1,d->body.top+1));
        DeleteObject(clip);
    }else if(d->tabs())CHECK(bar.bottom==body.top&&body.left==work.left&&bar.right==work.right);
    else CHECK(bar.right==body.left&&body.top==work.top&&bar.bottom==work.bottom);
    if(d->mixed())CHECK(d->headerPixels==d->body.top);else CHECK(d->headerPixels==CecDockHeaderHeightAtDpi(body.right-body.left,body.bottom-body.top,GetDpiForWindow(d->root)));
    CHECK(!checkResize(d));
    RECT suggested=work;
    InflateRect(&suggested,-40,-40);
    testDpiTarget={};
    SendMessageW(d->root,WM_DPICHANGED,MAKELONG(144,144),reinterpret_cast<LPARAM>(&suggested));
    CHECK(EqualRect(&testDpiTarget,&work)&&!EqualRect(&suggested,&work));
    for(WPARAM full:{0u,1u}){
        NCCALCSIZE_PARAMS nc{};
        nc.rgrc[0]=work;InflateRect(&nc.rgrc[0],8,8);
        CHECK(!SendMessageW(d->root,WM_NCCALCSIZE,full,reinterpret_cast<LPARAM>(&nc)));
        CHECK(EqualRect(&nc.rgrc[0],&work));
    }
    return 0;
}
static int rearrangeMaximized(Dock* d,Dock* peer,int mode){
    CHECK(IsZoomed(d->root)&&!get(d->root,parked)&&get(peer->root,parked));
    d->mode=mode;d->expanded=218;d->transition(false);
    const int last=int(d->rows.size())-1;
    CHECK(last>0);
    const auto bounds=Dock::box(d->root),area=d->body;
    auto point=[&](int i){
        return d->tabs()?POINT{d->px(66+d->tabWidth()*i+d->tabWidth()/2),d->px(24)}:
            POINT{d->px(16),d->px(d->header+d->rowCenter(i))};
    };
    for(int n=0;n<5;n++){
        int src=n%2?last:0,dst=last-src;
        auto a=point(src),z=point(dst);
        if(n==1){if(d->tabs())z.y=0;else z.x=0;}
        if(n==2){ // unused space after the last item, before the end control
            if(d->tabs())z.x=d->px(d->width-114);
            else z.y=d->px(d->height-d->rowStep()-10);
        }
        if(n==3){if(d->tabs())z.y=d->body.top+1;else z.x=d->body.left+1;}
        if(n==4){if(d->tabs())z.y=-1;else z.x=-1;}
        auto picked=d->rows[src].id;
        auto expected=d->rows;
        if(src==0)std::rotate(expected.begin(),expected.begin()+1,expected.end());
        else std::rotate(expected.begin(),expected.end()-1,expected.end());
        auto part=d->partAt(a),up=d->partAt(z);
        CHECK(part==entry+src);
        CHECK(ClientToScreen(d->bar,&a)&&ClientToScreen(d->bar,&z));
        CHECK(!d->beginPress(part,a));
        d->track(z,nullptr);
        CHECK(d->sorting()&&!d->detach);
        CHECK(d->dropIndex==dst);
        if(n==2){
            d->finish(true);pump();
            CHECK(d->rows[src].id==picked&&peer->rows[src].id==picked);
            CHECK(!d->beginPress(part,a));
            d->track(z,nullptr);
            CHECK(d->dropIndex==dst);
        }
        d->finish(false,z,up);pump();
        CHECK(d->rows[dst].id==picked&&peer->rows[dst].id==picked);
        CHECK(d->preferred==peer->preferred&&d->preferred.size()==expected.size());
        for(int i=0;i<=last;i++)CHECK(d->preferred[i]==expected[i].id&&peer->rows[i].id==expected[i].id);
        CHECK(IsZoomed(d->root)&&!get(d->root,parked)&&get(peer->root,parked));
        auto after=Dock::box(d->root);
        CHECK(EqualRect(&after,&bounds)&&EqualRect(&d->body,&area));
    }
    auto start=point(0),control=point(1);
    if(d->tabs())control.x=d->px(d->width-48);
    else control.y=d->px(d->height-22);
    auto prior=d->preferred;
    CHECK(ClientToScreen(d->bar,&start)&&ClientToScreen(d->bar,&control));
    CHECK(!d->beginPress(entry,start));
    d->track(control,nullptr);
    CHECK(d->sorting()&&d->dropIndex==-1&&d->dragOffset==0);
    d->finish(false,control,d->tabs()?settings:pop);pump();
    CHECK(d->preferred==prior&&peer->preferred==prior&&d->shared());
    return 0;
}
// A final rectangle alone misses an exposed unpainted window or a transient
// restore. Observe real placement messages on the private desktop.
struct SwitchTrace {
    HWND incoming{},outgoing{};
    RECT work{};
    int painted=0,early=0,intermediate=0,wrongPaint=0;
    Dock* cancelFrom=nullptr;
    bool expectMax=true;
    static LRESULT CALLBACK cancelDuringPrep(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data){
        auto& d=*reinterpret_cast<Dock*>(data);
        if(m==WM_WINDOWPOSCHANGING&&get(d.root,request))d.choose(d.root,false);
        return DefSubclassProc(h,m,w,l);
    }
    bool above()const{
        for(HWND h=GetWindow(incoming,GW_HWNDPREV);h;h=GetWindow(h,GW_HWNDPREV))
            if(h==outgoing)return false;
        return true;
    }
    static LRESULT CALLBACK observe(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data){
        auto& t=*reinterpret_cast<SwitchTrace*>(data);
        if(h==t.incoming&&IsWindowVisible(h)){
            if(m==WM_WINDOWPOSCHANGED||m==WM_SIZE||m==WM_PAINT){
                if(!t.painted&&(!IsWindowVisible(t.outgoing)||IsIconic(t.outgoing)||t.above()))++t.early;
                auto r=Dock::box(h);
                if(!EqualRect(&r,&t.work))++t.intermediate;
                if(m==WM_PAINT&&(!EqualRect(&r,&t.work)||(IsZoomed(h)!=FALSE)!=t.expectMax))++t.wrongPaint;
                if(m==WM_PAINT){
                    RECT from{},to{};
                    if(!CecDockArea(t.outgoing,&from)||!CecDockArea(h,&to)||!EqualRect(&from,&to))
                        ++t.wrongPaint;
                }
            }
        }
        auto result=DefSubclassProc(h,m,w,l);
        if(m==WM_PAINT&&h==t.incoming&&IsWindowVisible(h)){
            if(!t.painted&&(!IsWindowVisible(t.outgoing)||IsIconic(t.outgoing)||t.above()))++t.early;
            if(!t.painted&&t.cancelFrom)t.cancelFrom->choose(t.outgoing,false);
            ++t.painted;
        }
        return result;
    }
};
static int exercisePlacement(int hosts,bool combined){
    const auto id=GetTickCount64()*100000+GetCurrentProcessId()+851+hosts;
    vector<Dock*> apps;
    for(int i=0;i<hosts;++i){
        // Also cover workspace-only peers without granting installer or catalog access.
        const DWORD ids[]={1,2,3,4,5,6,7,8};
        const LPCWSTR titles[]={L"CriticalRGB",L"Critical Backgrounds",L"AllMyStuff",L"Critical Support",
            L"Critical Sound",L"Critical Video",L"Critical ReadyCheck",L"Critical Studio"};
        // Studio must be a cold incoming peer, not just the starting host.
        int index=(i+7)%8;
        auto d=hosts==8?testHost(ids[index],titles[index],id,false):host(i,id);
        CHECK(d&&d->hiddenTest);
        if(d->appId==8)SetWindowLongW(d->root,GWL_STYLE,GetWindowLongW(d->root,GWL_STYLE)|WS_CLIPCHILDREN);
        d->tray.reset();
        auto ex=GetWindowLongW(d->root,GWL_EXSTYLE);
        SetWindowLongW(d->root,GWL_EXSTYLE,ex|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW);
        if(i){d->join(apps.back()->root);pump();}
        apps.push_back(d);
    }
    CHECK(apps.back()->rows.size()==apps.size()&&get(apps.front()->root,parked));
    // Use the production placement, parking and layout path after joining.
    for(auto d:apps)d->hiddenTest=false;
    int selected=hosts-1;
    auto visible=apps[selected];
    for(int round=0;round<3;round++){
        CHECK(WritePrivateProfileStringW(L"Fixture",L"Navigation",std::to_wstring(combined?(round%2?6:4):round).c_str(),visible->store.c_str()));
        CHECK(WritePrivateProfileStringW(L"Fixture",L"SidebarWidth",L"218",visible->store.c_str()));
        visible->collect(false);if(combined){visible->notify(true);pump();}
        const RECT before{31+round*11,44,931+round*11,624+round*9};
        visible->reveal(before);pump();
        auto baseline=Dock::box(visible->root);
        CHECK(EqualRect(&baseline,&before));
        CHECK(!checkResize(visible));
        WINDOWPLACEMENT p{sizeof p};
        CHECK(GetWindowPlacement(visible->root,&p));
        const auto normal=p.rcNormalPosition;
        p.showCmd=SW_SHOWMAXIMIZED;
        CHECK(SetWindowPlacement(visible->root,&p));pump();
        CHECK(IsZoomed(visible->root));
        const auto large=Dock::box(visible->root);
        CHECK(!checkMaxClient(visible));
        if(!combined){std::printf("Placement hosts=%d layout=%d zoomed=%d parked=%d peer=%d\n",hosts,round,int(IsZoomed(visible->root)),int(get(visible->root,parked)),int(get(apps[(selected+1)%hosts]->root,parked)));CHECK(!rearrangeMaximized(visible,apps[(selected+1)%hosts],round));}
        else for(int transfer=0;transfer<6;transfer++){
            auto d=visible;
            const bool fromTab=transfer%2;
            CHECK(d->mixed()&&d->body.left>0&&d->body.top>0);
            POINT tab{d->px(84),d->px(24)};
            POINT side{d->px(14),d->px(d->header+d->rowCenter(0))};
            auto start=fromTab?tab:side;
            auto dest=fromTab?side:tab;
            const int key=d->partAt(start);
            CHECK(key>=entry);
            auto moved=d->rows[key-entry].id;
            CHECK(ClientToScreen(d->bar,&start)&&ClientToScreen(d->bar,&dest));
            CHECK(!d->beginPress(key,start));
            for(int step=1;step<=12;++step)
                d->track({start.x+(dest.x-start.x)*step/12,start.y+(dest.y-start.y)*step/12},nullptr,step==12);
            CHECK(!d->detach&&d->crossing&&d->dropIndex>=0);
            d->finish(false,dest,0);pump();
            CHECK(d->savedTop(moved)!=fromTab&&IsZoomed(d->root)&&!checkMaxClient(d));
            CHECK(!get(d->root,parked));
            for(auto a:apps){
                CHECK(a->topCount()==d->topCount());
                CHECK(a->sideCount()==d->sideCount());
            }
        }
        const auto orderAfterTransfers=visible->rows;
        const auto viewport=visible->body;
        const auto savedOrder=visible->preferred;
        for(int i=0;i<std::max(5,hosts)+hosts;++i){
            auto other=visible;
            selected=(selected+1)%hosts;
            visible=apps[selected];
            // Some hosts show a parked window before asking the group to
            // switch. Force a visible, unaligned peer behind the outgoing
            // frame so this case does not depend on Windows message timing.
            if(!combined&&hosts==2&&round==0&&i==0){
                CHECK(get(visible->root,parked));
                CHECK(SetWindowPos(visible->root,other->root,80,80,740,510,
                    SWP_SHOWWINDOW|SWP_NOACTIVATE|SWP_NOOWNERZORDER));
                CHECK(IsWindowVisible(visible->root)&&!IsZoomed(visible->root));
            }
            SwitchTrace trace{visible->root,other->root,large};
            CHECK(SetWindowSubclass(trace.incoming,SwitchTrace::observe,909,reinterpret_cast<DWORD_PTR>(&trace)));
            other->choose(visible->root,false);pump();
            CHECK(RemoveWindowSubclass(trace.incoming,SwitchTrace::observe,909));
            if(trace.early||trace.intermediate||trace.wrongPaint||!trace.painted)
                printf("TRANSIENT id=%lu paints=%d early=%d bounds=%d wrongPaint=%d\n",
                       visible->appId,trace.painted,trace.early,trace.intermediate,trace.wrongPaint);
            CHECK(trace.painted&&!trace.early&&!trace.intermediate&&!trace.wrongPaint);
            CHECK(!get(visible->root,parked)&&get(other->root,parked));
            CHECK(visible->rows.size()==apps.size()&&visible->preferred==savedOrder);
            for(int j=0;j<hosts;j++)CHECK(visible->rows[j].id==(combined?orderAfterTransfers[j].id:savedOrder[j]));
            CHECK(IsZoomed(visible->root));
            CHECK(!checkMaxClient(visible));
            CHECK(visible->mode==DWORD(combined?(round%2?6:4):round)&&EqualRect(&viewport,&visible->body));
            auto now=Dock::box(visible->root);
            CHECK(EqualRect(&now,&large));
            CHECK(GetWindowPlacement(visible->root,&p));
            CHECK(EqualRect(&p.rcNormalPosition,&normal));
        }
        // Clicking back on the current app during the next paint cancels
        // the switch. No foreground activation or input injection required.
        auto pending=apps[(selected+1)%hosts];
        SwitchTrace cancelled{pending->root,visible->root,large};
        cancelled.cancelFrom=visible;
        CHECK(SetWindowSubclass(pending->root,SwitchTrace::observe,909,reinterpret_cast<DWORD_PTR>(&cancelled)));
        visible->choose(pending->root,false);pump();
        CHECK(RemoveWindowSubclass(pending->root,SwitchTrace::observe,909));
        CHECK(cancelled.painted&&!cancelled.early&&!cancelled.intermediate&&!cancelled.wrongPaint);
        CHECK(get(pending->root,parked)&&!IsWindowVisible(pending->root));
        CHECK(!get(visible->root,parked)&&IsWindowVisible(visible->root)&&!checkMaxClient(visible));
        p.showCmd=SW_SHOWMINNOACTIVE;
        CHECK(SetWindowPlacement(visible->root,&p));pump();
        CHECK(IsIconic(visible->root));
        for(auto d:apps)if(d!=visible)CHECK(get(d->root,parked));
        CHECK(GetWindowPlacement(visible->root,&p));
        CHECK(EqualRect(&p.rcNormalPosition,&normal));
        p.showCmd=SW_SHOWNOACTIVATE;p.flags=0;
        CHECK(SetWindowPlacement(visible->root,&p));pump();
        auto after=Dock::box(visible->root);
        CHECK(!IsZoomed(visible->root)&&!IsIconic(visible->root)&&EqualRect(&after,&before));
        CHECK(!checkResize(visible));
        // The caption buttons use system commands. A saved placement alone
        // does not exercise Windows' calculation of the maximized frame.
        SendMessageW(visible->root,WM_SYSCOMMAND,SC_MAXIMIZE,0);pump();
        CHECK(IsZoomed(visible->root)&&!checkMaxClient(visible));
        CHECK(EqualRect(&visible->body,&viewport));
        SendMessageW(visible->root,WM_SYSCOMMAND,SC_RESTORE,0);pump();
        after=Dock::box(visible->root);
        CHECK(!IsZoomed(visible->root)&&EqualRect(&after,&before)&&!checkResize(visible));
        visible->readOrder();
        CHECK(visible->preferred==savedOrder&&visible->rows[0].id==orderAfterTransfers[0].id);
        // The next peer is still maximized. It must never expose its own
        // restore bounds or win after a second selection during first paint.
        CHECK(IsZoomed(pending->root));
        const RECT target{before.left+11,before.top+8,before.right+61,before.bottom+21};
        CHECK(SetWindowPos(visible->root,nullptr,target.left,target.top,target.right-target.left,
                           target.bottom-target.top,SWP_NOACTIVATE|SWP_NOZORDER));
        pump();
        // A second selection may arrive even earlier, as the hidden
        // navigation child is rebuilt before the window is shown.
        CHECK(SetWindowSubclass(pending->bar,SwitchTrace::cancelDuringPrep,910,reinterpret_cast<DWORD_PTR>(visible)));
        visible->choose(pending->root,false);pump();
        CHECK(RemoveWindowSubclass(pending->bar,SwitchTrace::cancelDuringPrep,910));
        CHECK(!get(visible->root,request)&&get(pending->root,parked)&&IsZoomed(pending->root));
        for(bool cancel:{true,false}){
            SwitchTrace trace{pending->root,visible->root,target};
            trace.expectMax=false;
            if(cancel)trace.cancelFrom=visible;
            CHECK(SetWindowSubclass(pending->root,SwitchTrace::observe,909,reinterpret_cast<DWORD_PTR>(&trace)));
            visible->choose(pending->root,false);pump();
            CHECK(RemoveWindowSubclass(pending->root,SwitchTrace::observe,909));
            const bool kept=get(pending->root,parked)&&!IsWindowVisible(pending->root);
            printf("RESTORED hosts=%d cancel=%d kept=%d paints=%d early=%d bounds=%d wrongPaint=%d\n",
                hosts,cancel,kept,trace.painted,trace.early,trace.intermediate,trace.wrongPaint);
            CHECK(trace.painted&&!trace.early&&!trace.intermediate&&!trace.wrongPaint);
            CHECK(kept==cancel&&bool(get(visible->root,parked))!=cancel);
            if(!cancel){
                selected=(selected+1)%hosts;
                visible=pending;
            }
        }
    }
    for(auto d:apps)d->hiddenTest=true;
    for(auto d:apps)DestroyWindow(d->root);
    pump();
    printf("Hosts tested: %d\n",hosts);
    puts("PASS work area, all edge hits, inflated client correction, caption maximize/restore, header and viewport continuity");
    puts(combined?"PASS 18 maximized transfers with both strips, expanded and compact":"PASS 15 maximized reorders, cancel and control guards in sidebar, tabs and compact rail");
    printf("PASS %d maximized switches, first paint behind prior, 3 cancellations, 3 restore rectangles and 3 native minimize/restore cycles\n",3*(std::max(5,hosts)+hosts));
    return 0;
}
static bool flashOnly=false;
static thread_local int acceptedNC=0,normalActivation=0;
static LRESULT CALLBACK nativeFrameHost(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR){
    if(m==WM_NCCALCSIZE)return 0;
    // A framework can route activation through a fresh default call,
    // dropping the no-paint hint from an earlier subclass.
    if(m==WM_NCACTIVATE){++acceptedNC;return DefWindowProcW(h,m,w,0);}
    if(m==0x00AE||m==0x00AF){++acceptedNC;return 0;}
    if(m==WM_ACTIVATE)++normalActivation;
    return DefSubclassProc(h,m,w,l);
}
static int exerciseFlash(){
    const auto id=fresh();
    auto a=testHost(6,L"Peer",id,false);
    HWND h=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,L"STATIC",L"Frame",
        WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,0,0,1000,640,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    CHECK(a&&a->hiddenTest&&h&&SetWindowSubclass(h,nativeFrameHost,99,0));
    auto d=new Dock();
    CHECK(d->attach(h,5,id)&&d->hiddenTest);
    int round=DWMWCP_ROUND,original=0;
    auto corner=[&](int& value){
        return SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_WINDOW_CORNER_PREFERENCE,&value,sizeof value));
    };
    bool hasCorners=SUCCEEDED(DwmSetWindowAttribute(h,DWMWA_WINDOW_CORNER_PREFERENCE,&round,sizeof round))&&corner(original);
    d->join(a->root);pump();d->hiddenTest=false;
    CHECK(d->groupedFrame);
    const RECT target{20,10,1338,946};
    d->reveal(target);pump();d->size();
    CHECK(IsWindowVisible(h)&&IsWindowVisible(d->bar));
    auto sample=[&](){
        GdiFlush();
        HDC dc=GetDC(d->bar);
        RECT r{};GetClientRect(d->bar,&r);
        vector<COLORREF> pixels{GetPixel(dc,3,160),GetPixel(dc,4,410),GetPixel(dc,20,r.bottom-3)};
        ReleaseDC(d->bar,dc);
        return pixels;
    };
    auto paint=[&](){RedrawWindow(d->bar,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_NOERASE);};
    paint();const auto clean=sample();
    CHECK(std::find(clean.begin(),clean.end(),CLR_INVALID)==clean.end());
    DefWindowProcW(h,WM_NCACTIVATE,TRUE,0);
    const auto native=sample();
    printf("Direct native paint changed edge pixels: %d, %d, %d\n",
        native[0]!=clean[0],native[1]!=clean[1],native[2]!=clean[2]);
    paint();
    for(int i=0;i<6;++i){
        const auto before=sample();
        int forwarded=acceptedNC;
        CHECK(SendMessageW(h,WM_NCACTIVATE,i%2,0));
        SendMessageW(h,WM_NCPAINT,1,0);
        SendMessageW(h,0x00AE,0,0);
        SendMessageW(h,0x00AF,0,0);
        CHECK(before==sample()&&acceptedNC==forwarded);
    }
    int count=normalActivation;
    SendMessageW(h,WM_ACTIVATE,WA_INACTIVE,0);
    CHECK(normalActivation==count+1&&(GetWindowLongW(h,GWL_STYLE)&WS_THICKFRAME));
    // Simulate a parked host resetting its DWM preference between switches.
    d->park();
    if(hasCorners)CHECK(SUCCEEDED(DwmSetWindowAttribute(h,DWMWA_WINDOW_CORNER_PREFERENCE,&round,sizeof round)));
    d->reveal(target);pump();
    int current=0;
    if(hasCorners)CHECK(corner(current)&&current==DWMWCP_DONOTROUND);
    d->setGroupedFrame(false);
    if(hasCorners)CHECK(corner(current)&&current==original);
    int forwarded=acceptedNC;
    SendMessageW(h,WM_NCACTIVATE,FALSE,0);
    CHECK(acceptedNC==forwarded+1);
    // A pre-shaped WebView host keeps its region and still shares the
    // group's shadow policy. Test both entering and leaving this state.
    d->hiddenTest=true;
    HRGN custom=CreateRoundRectRgn(0,0,1319,937,16,16);
    CHECK(custom&&SetWindowRgn(h,custom,FALSE));
    d->setGroupedFrame(true);
    CHECK(!d->ownsOutline);
    if(hasCorners)CHECK(corner(current)&&current==DWMWCP_DONOTROUND);
    d->setGroupedFrame(false);
    RECT region{};
    CHECK(GetWindowRgnBox(h,&region)==COMPLEXREGION&&region.right==1318&&region.bottom==936);
    if(hasCorners)CHECK(corner(current)&&current==original);
    DestroyWindow(h);DestroyWindow(a->root);pump();
    puts("PASS grouped edge pixels, activation, resize style, parked corner policy and standalone restoration");
    return 0;
}
static DWORD WINAPI privatePlacementThread(void* ptr){
    auto desktop=static_cast<HDESK>(ptr);
    if(!SetThreadDesktop(desktop))return 2;
    BOOL input=TRUE;DWORD bytes=0;
    if(!GetUserObjectInformationW(desktop,UOI_IO,&input,sizeof input,&bytes)||input)return 3;
    if(!SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))return 4;
    if(flashOnly)return exerciseFlash();
    for(bool combined:{false,true})for(int hosts:{2,int(market::count),8})if(exercisePlacement(hosts,combined))return 1;
    return 0;
}
static int isolatedPlacement(){
    auto name=L"CECPlacement"+std::to_wstring(fresh());
    HDESK desk=CreateDesktopW(name.c_str(),nullptr,nullptr,0,
        DESKTOP_CREATEWINDOW|DESKTOP_READOBJECTS|DESKTOP_WRITEOBJECTS|DESKTOP_ENUMERATE,nullptr);
    if(!desk){printf("No private desktop %lu\n",GetLastError());return 2;}
    HANDLE worker=CreateThread(nullptr,0,privatePlacementThread,desk,0,nullptr);
    if(!worker){CloseDesktop(desk);return 2;}
    DWORD result=2;
    if(WaitForSingleObject(worker,90000)==WAIT_OBJECT_0)GetExitCodeThread(worker,&result);
    CloseHandle(worker);CloseDesktop(desk);
    return int(result);
}
