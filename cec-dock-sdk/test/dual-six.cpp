// Reuse only the existing isolated host factory and local message pump.
#define main unused_tray_main
#include "tray.cpp"
#undef main
int main(){
    static_assert(count==6);
    int moves=0,switches=0,restarts=0;
    for(int round=0;round<6;round++){
        auto domain=fresh();
        Dock* apps[count]{};
        for(int i=0;i<count;i++){
            apps[i]=host(i,domain);
            CHECK(apps[i]&&apps[i]->hiddenTest&&!IsWindowVisible(apps[i]->root));
            if(i){apps[i]->join(apps[i-1]->root);pump();}
        }
        int active=count-1;
        apps[active]->click(both);pump();
        for(int n=0;n<24;n++){
            auto d=apps[active];
            CHECK(d->mixed()&&d->shared()&&d->rows.size()==count);
            if(n%4==2){d->click(fold);pump();}
            auto source=apps[(n+round)%count];
            int i=0;
            while(i<count&&d->rows[i].root!=source->root)i++;
            CHECK(i<count);
            bool fromTop=d->onTop(i);
            int k=i-d->sideCount();
            auto tab=[&](int j){return POINT{d->px(66+j*d->tabWidth()+15),d->px(24)};};
            auto row=[&](int j){return POINT{d->px(16),d->px(d->header+d->rowCenter(j))};};
            auto p=fromTop?tab(k):row(i);
            auto dest=fromTop?row(0):tab(0);
            int id=d->partAt(p);
            CHECK(id==entry+i);
            auto before=d->topCount();
            CHECK(ClientToScreen(d->bar,&p)&&ClientToScreen(d->bar,&dest));
            d->beginPress(id,p);
            for(int j=1;j<=12;j++){
                POINT mid{p.x+(dest.x-p.x)*j/12,p.y+(dest.y-p.y)*j/12};
                d->track(mid,nullptr,j==12);
            }
            CHECK(!d->detach&&d->crossing&&d->dropIndex>=0);
            d->finish(false,dest,0);pump();
            CHECK(d->topCount()==before+(fromTop?-1:1)&&!get(d->root,parked));
            moves++;
            for(auto a:apps){
                CHECK(a->sideCount()==d->sideCount()&&a->topCount()==d->topCount());
                CHECK(a->body.left>0&&a->body.top>0&&a->groupedFrame&&!IsWindowVisible(a->root));
                for(int j=0;j<count;j++)CHECK(a->rows[j].id==d->rows[j].id);
            }
            int next=(active+1)%count;
            d->choose(apps[next]->root,false);pump();
            CHECK(!get(apps[next]->root,parked)&&get(d->root,parked));
            active=next;switches++;
            if(n%6==3){
                int who=(n%12==3)?active:(active+2)%count;
                auto old=apps[who];bool onTab=old->savedTop(old->appId);
                CecDockUpdate(old->root,restarting);DestroyWindow(old->root);pump();
                apps[who]=host(who,domain);
                CHECK(apps[who]&&CecDockResuming(apps[who]->root));
                CecDockReady(apps[who]->root);pump();
                CHECK(apps[who]->savedTop(apps[who]->appId)==onTab&&apps[who]->mixed());
                CHECK(!get(apps[active]->root,parked));restarts++;
            }
        }
        HWND handles[count]{};for(int i=0;i<count;i++)handles[i]=apps[i]->root;
        for(auto win:handles)if(IsWindow(win))DestroyWindow(win);pump();
    }
    printf("PASS 6 registered IDs, %d transfers, %d switches, %d restart handoffs\n",moves,switches,restarts);
    return 0;
}
