// Only hidden, same-thread windows and inert callbacks. No real inventory,
// network requests, installer execution or changes to the user's workspace.
static int sharedUpdates(){
    auto paint=[](HWND surface){
        RECT r{};GetClientRect(surface,&r);
        CHECK(r.right&&r.bottom);
        Bitmap bmp(r.right,r.bottom,PixelFormat32bppRGB);
        Graphics g(&bmp);auto dc=g.GetHDC();
        SendMessageW(surface,WM_PRINTCLIENT,(WPARAM)dc,0);g.ReleaseHDC(dc);
        return 0;
    };
    auto hits=[](Dock* d){return get(d->root,L"CEC.Test.OfferCount");};
    {
        auto domain=fresh();
        auto a=host(0,domain),b=host(1,domain),c=host(2,domain),outside=host(3,domain);
        CHECK(a&&b&&c&&outside);
        b->join(a->root);pump();c->join(b->root);pump();c->configure(0);pump();
        auto& drawer=static_cast<Tray&>(*c->tray);
        for(auto d:{a,b,c,outside})CecDockBindOffer(d->root,recordOffer);
        CecDockUpdate(a->root,staged);CecDockUpdate(outside->root,staged);pump();
        // An installed shortcut can point at an already running standalone app.
        drawer.refresh(true);
        CHECK(c->sidebarUpdates().size()==1); // uninstalled fixture
        drawer.rows[3].state=State::installed;drawer.arrange();
        CHECK(!paint(c->bar)&&c->sideOffers.size()==2);
        auto id=outside->appId;
        auto button=Dock::arrowPart(id);
        auto slot=c->sideSlot(shortcut+3);
        CHECK(slot>=0);
        auto at=c->arrowCenter(slot);
        POINT pt{c->px(at.x),c->px(c->header+at.y)};
        CHECK(c->partAt(pt)==button);
        c->beginPress(button,pt);
        CecDockUpdate(outside->root,staged);pump();
        c->finish(false,pt,c->partAt(pt));pump();
        CHECK(!hits(outside)); // replacement must not inherit a click
        CHECK(!paint(c->bar)&&c->partAt(pt)==button);
        c->beginPress(button,pt);
        auto original=get(outside->root,group);
        put(outside->root,group,fresh());
        c->finish(false,pt,c->partAt(pt));pump();
        CHECK(!hits(outside));
        put(outside->root,group,original);
        CHECK(!paint(c->bar)&&c->partAt(pt)==button);
        c->beginPress(button,pt);c->finish(false,pt,c->partAt(pt));pump();
        CHECK(hits(outside)==1&&!paint(c->bar)&&c->sideOffers.size()==1);
        CHECK(!c->navFrame.find(id).action&&c->partAt(pt)!=button);
        CecDockUpdate(outside->root,staged);pump();
        drawer.toggle();drawer.rows[3].state=State::installed;drawer.arrange();
        CHECK(!paint(drawer.panel)&&drawer.updateFrame.actions.size()==2);
        CHECK(drawer.buttonOffer(Tray::update+3).window==outside->root);
        auto old=drawer.updateFrame;
        DestroyWindow(outside->root);pump();
        CHECK(c->staleUpdates(old));
        CHECK(!paint(drawer.panel)&&drawer.updateFrame.actions.size()==1);
        CHECK(!drawer.buttonOffer(Tray::update+3));
        for(auto d:{a,b,c})DestroyWindow(d->root);
        pump();
    }
    const auto domain=fresh();
    Dock* apps[count]{};
    for(int i=0;i<count;++i){
        auto d=apps[i]=host(i,domain);CHECK(d);
        CecDockBindOffer(d->root,recordOffer);
        if(i){d->join(apps[i-1]->root);pump();}
    }
    auto selectedHost=apps[count-1];
    auto check=[&](const Dock::UpdateFrame& frame){
        CHECK(frame.actions.size()==2);
        for(int i=0;i<count;++i){
            auto item=frame.find(apps[i]->appId);
            CHECK(item.owner==apps[i]->root);
            CHECK(bool(item.action)==(i==0||i==4));
            CHECK((item.stage==staged)==bool(item.action));
            if(item.action)CHECK(item.action.matches(selectedHost->offerFor(apps[i]->root)));
        }
        return 0;
    };
    for(int i:{0,4,5})CecDockUpdate(apps[i]->root,staged);
    CecDockBindOffer(apps[5]->root,nullptr); // unbound stage 2
    CecDockUpdate(apps[2]->root,verifying);
    auto pending=selectedHost->offerFor(apps[4]->root);
    selectedHost->releaseOffer(pending,pending);pump();
    CHECK(apps[4]->queuedOffer&&!paint(selectedHost->bar));
    CHECK(!selectedHost->navFrame.find(apps[4]->appId).action);
    CecDockUpdate(apps[4]->root,staged);CecDockUpdate(apps[2]->root,idle);pump();
    int switches=0;
    for(int mode:{0,2,1,4,6}){
        CHECK(selectedHost->saveTop(apps[4]->appId,true));
        selectedHost->configure(mode);pump();
        for(auto d:apps){
            // Simulate a parked host that missed prior frames and inventory.
            d->navFrame={};d->sideOffers.clear();
            auto& tray=static_cast<Tray&>(*d->tray);
            tray.rows[0].state=State::available;
            tray.rows[4].state=State::unknown;
            selectedHost->choose(d->root,false);pump();selectedHost=d;
            CHECK(!get(d->root,parked)&&!IsWindowVisible(d->root));
            CHECK(!paint(d->bar)&&!check(d->navFrame));
            CHECK(d->sideOffers.size()==((mode==0||mode==4)?2u:0u));
            tray.toggle();pump();
            CHECK(!paint(tray.panel)&&!check(tray.updateFrame));
            CHECK(tray.enabled(Tray::allId));
            for(int i=0;i<count;++i)CHECK(bool(tray.buttonOffer(Tray::update+i))==(i==0||i==4));
            tray.toggle();pump();++switches;
        }
    }
    CecDockUpdate(apps[0]->root,idle);pump();
    CHECK(!paint(selectedHost->bar)&&selectedHost->navFrame.actions.size()==1);
    for(auto d:apps){CHECK(!hits(d));DestroyWindow(d->root);}
    pump();
    printf("PASS %d first-frame switches, owner tokens, drawer/rail/tabs, queue, replacement and exit\n",switches);
    return 0;
}
