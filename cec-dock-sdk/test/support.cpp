// Private hidden windows. Never enumerate installed packages or start setup.
#define main unused_tray_main
#include "tray.cpp"
#undef main

int main(){
    static_assert(count==6);
    for(auto& p:products)CHECK(p.id!=supportHost);
    for(int mode:{0,1,2,4,6}){
        const auto domain=fresh();
        auto support=testHost(supportHost,L"Critical Support",domain,true);
        CHECK(support&&support->hiddenTest&&CecMarketplaceAttach(support->root));
        auto& tray=static_cast<Tray&>(*support->tray);
        CHECK(!tray.hasWorker());
        support->click(handle);pump();
        CHECK(tray.open&&support->body.left>0);
        for(int i=0;i<count;++i){
            CHECK(tray.canInstall(i));
            tray.action(Tray::first+i);
            CHECK(tray.active==i&&tray.rows[i].state==State::checking);
            CHECK(!tray.canInstall((i+1)%count));
            tray.finish(State::failed);
        }
        tray.toggle();
        auto a=host(0,domain),b=host(1,domain);
        CHECK(a&&b);
        a->configure(mode);b->join(a->root);pump();
        support->join(b->root);pump();
        CHECK(support->shared()&&support->rows.size()==3);
        support->choose(a->root,false);pump();
        a->choose(support->root,false);pump();
        CHECK(!get(support->root,parked));
        CHECK(tray.shortcuts.size()==count-2);
        for(int i=0;i<count;++i){
            CHECK(tray.canInstall(i)==(i>=2));
            CHECK(tray.downloadable(shortcut+i)==(i>=2));
        }
        if(!support->tabs()){
            support->click(downloadShortcut+2);
            CHECK(tray.open&&tray.active==2);
            tray.finish(State::failed);
            tray.toggle();
        }
        auto ams=testHost(3,L"AllMyStuff",domain,false);
        CHECK(ams&&!CecMarketplaceAttach(ams->root));
        HWND roots[]={ams->root,support->root,b->root,a->root};
        for(auto h:roots)if(IsWindow(h))DestroyWindow(h);
        pump();
    }
    return 0;
}
