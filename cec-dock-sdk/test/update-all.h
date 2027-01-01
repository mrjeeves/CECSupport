// Private windows only. Exercise real hit testing, paint and message delivery
// with inert host callbacks, including an offer replaced during capture.
static int updateAllCases(){
    for(int mode:{0,1,2,4,6}){
        const auto domain=fresh();
        auto a=host(0,domain),b=host(1,domain),c=host(2,domain);
        CHECK(a&&b&&c&&a->hiddenTest&&b->hiddenTest&&c->hiddenTest);
        b->join(a->root);pump();c->join(b->root);pump();c->configure(mode);pump();
        auto& t=static_cast<Tray&>(*c->tray);
        for(auto d:{a,b,c})CecDockBindOffer(d->root,recordOffer);
        const bool drawer=mode!=0&&mode!=4;
        if(drawer)t.toggle();
        pump();
        auto paint=[&](LPCWSTR output=nullptr){
            HWND h=drawer?t.panel:c->bar;
            RECT bounds{};GetClientRect(h,&bounds);
            Bitmap bmp(bounds.right,bounds.bottom,PixelFormat32bppRGB);
            {Graphics g(&bmp);auto dc=g.GetHDC();SendMessageW(h,WM_PRINTCLIENT,(WPARAM)dc,0);g.ReleaseHDC(dc);}
            CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
            if(output)CHECK(bmp.Save(output,&png)==Ok);
            return 0;
        };
        auto offers=[&](){return int(drawer?t.updateFrame.actions.size():c->sideOffers.size());};
        auto point=[&](){return POINT{c->px(70),c->px((drawer?t.head()+48:c->header+c->headingHeight())+17)};};
        auto hit=[&](){return drawer?t.hit(point()):c->partAt(point());};
        auto press=[&](){if(drawer)t.beginPress(point());else c->beginPress(hit(),point());};
        auto release=[&](bool cancel){if(drawer)t.endPress(point(),cancel);else c->finish(cancel,point(),hit());};
        auto hits=[](Dock* d){return get(d->root,L"CEC.Test.OfferCount");};
        const int button=drawer?Tray::allId:updateAll;
        CHECK(!paint()&&!offers()&&hit()!=button);
        CecDockUpdate(a->root,staged);pump();
        CHECK(!paint()&&offers()==1&&hit()!=button);
        CecDockUpdate(b->root,staged);pump();
        CHECK(!paint(mode==0?L"update-sidebar.png":mode==1?L"update-drawer.png":mode==4?L"update-both.png":nullptr));
        CHECK(offers()==2&&hit()==button);
        if(drawer){
            CHECK(t.hit({c->px(30),c->px(t.topOf(t.shown.front())+22)})==Tray::select+t.shown.front());
            t.scrollBy(80);CHECK(!paint()&&hit()==button);t.scrollBy(-80);
        }else CHECK(c->partAt({c->px(32),c->px(c->header+c->rowCenter(0))})==entry);
        press();release(true);pump();CHECK(!hits(a)&&!hits(b));
        press();
        CecDockUpdate(b->root,staged); // same HWND, different offer token
        CecDockUpdate(c->root,staged); // newly appearing offer
        pump();CHECK(!paint());release(false);pump();
        CHECK(hits(a)==1&&!hits(b)&&!hits(c)&&!b->queuedOffer&&!c->queuedOffer);
        CecDockUpdate(a->root,verifying);pump();CHECK(!paint()&&offers()==2);
        if(drawer){
            SendMessageW(t.panel,WM_KEYDOWN,VK_DOWN,0);CHECK(t.keyFocus==button);
            SendMessageW(t.panel,WM_KEYDOWN,VK_RETURN,0);
        }else{press();release(false);}
        press();release(false); // duplicate before either window runs
        CHECK(c->pendingClicks.size()==2);pump();
        CHECK(!hits(b)&&!hits(c)&&c->queuedOffer&&b->queuedOffer);
        CHECK(!paint()&&!offers()&&hit()!=button);
        CecDockUpdate(a->root,idle);pump();b->dispatchOffer();c->dispatchOffer();
        CHECK(hits(b)+hits(c)==1);
        auto firstHost=hits(b)?b:c,secondHost=hits(b)?c:b;
        CecDockUpdate(firstHost->root,downloading);secondHost->dispatchOffer();CHECK(!hits(secondHost));
        CecDockUpdate(firstHost->root,idle);secondHost->dispatchOffer();pump();
        CHECK(hits(a)==1&&hits(b)==1&&hits(c)==1);
        for(auto d:{a,b,c})DestroyWindow(d->root);
        pump();std::printf("PASS Update all mode %d, count, cancel, pinned clicks, queue and duplicates\n",mode);
    }
    return 0;
}
