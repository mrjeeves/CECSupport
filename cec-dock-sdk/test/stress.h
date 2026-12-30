// Run from an empty private fixture directory with TrayTest.exe --stress.
// Only the fixture's own hidden, same-thread windows participate.
static int overlapRestarts(bool sequential){
    int passed=0;
    for(int round=0;round<12;++round){
        auto domain=GetTickCount64()*100000+GetCurrentProcessId()+round+2500;
        Dock* v[count]{};
        for(int i=0;i<count;++i){
            v[i]=host(i,domain);
            CHECK(v[i]&&v[i]->hiddenTest&&!IsWindowVisible(v[i]->root));
            if(i){v[i]->join(v[i-1]->root);pump();}
        }
        v[count-1]->configure(round%3);pump();
        const int a=sequential&&round%2?2:count-1,b=a==2?count-1:2;
        auto key=get(v[a]->root,group);
        if(round>=6||a!=count-1){v[count-1]->choose(v[round>=6?0:a]->root,false);pump();}
        CecDockBindOffer(v[b]->root,recordOffer);CecDockUpdate(v[b]->root,staged);pump();
        CHECK(v[a]->offerFor(v[b]->root));
        CecDockUpdate(v[a]->root,restarting);
        DestroyWindow(v[a]->root);v[a]=nullptr;pump();
        auto selected=[&](){
            for(auto d:v)if(d&&!get(d->root,parked))return d;
            return static_cast<Dock*>(nullptr);
        };
        auto cover=selected();CHECK(cover);
        // Route selection through the fixture's actual row handler. It
        // clears the highlight even when the cover is itself the target.
        auto row=std::find_if(cover->rows.begin(),cover->rows.end(),
            [&](const Row& r){return r.root==v[b]->root;});
        CHECK(row!=cover->rows.end());
        cover->click(entry+int(row-cover->rows.begin()));pump();
        CHECK(selected()==v[b]&&!v[b]->showingSlot());
        // A second confirmed click waits on its owner while the first app
        // is away. An independent stage change must invalidate that click.
        auto second=v[b]->offerFor(v[b]->root);CHECK(second);
        v[b]->releaseOffer(second,second);pump();
        CHECK(v[b]->queuedOffer&&!v[b]->offerFor(v[b]->root));
        CHECK(!get(v[b]->root,L"CEC.Test.OfferCount"));
        int resumed=0;
        if(sequential){
            v[a]=host(a,domain);CHECK(v[a]&&CecDockResuming(v[a]->root));
            CecDockReady(v[a]->root);pump();++resumed;
            v[b]->dispatchOffer();pump();
            CHECK(selected()==v[b]&&!v[b]->queuedOffer);
            CHECK(get(v[b]->root,L"CEC.Test.OfferCount")==1);
        }
        CecDockUpdate(v[b]->root,restarting);
        CHECK(!v[b]->queuedOffer);
        DestroyWindow(v[b]->root);v[b]=nullptr;pump();
        auto survivor=selected();CHECK(survivor);
        auto placeholders=survivor->rows.size()-(count-(sequential?1:2));
        for(int i: {round%2?a:b,round%2?b:a}){
            if(sequential&&i==a)continue;
            v[i]=host(i,domain);CHECK(v[i]);
            if(CecDockResuming(v[i]->root)){++resumed;CecDockReady(v[i]->root);}
            pump();
        }
        int visible=0,joined=0;
        for(auto peer:v){
            CHECK(!IsWindowVisible(peer->root));
            if(!get(peer->root,parked))++visible;
            if(get(peer->root,group)==key&&peer->rows.size()==count)++joined;
        }
        printf("mode=%d firstReturn=%d placeholders=%zu resumed=%d joined=%d unparked=%d lastSelected=%d\n",
            round%3,(sequential||round%2)?a:b,placeholders,resumed,joined,visible,selected()==v[b]);
        if(placeholders==size_t(sequential?1:2)&&resumed==2&&visible==1&&joined==count&&selected()==v[b])++passed;
        HWND windows[count]{};
        for(int i=0;i<count;++i)windows[i]=v[i]->root;
        for(auto h:windows)if(IsWindow(h))DestroyWindow(h);
        pump();
    }
    printf("%s handoffs passed %d/12\n",sequential?"Sequential":"Overlapping",passed);
    return passed==12?0:1;
}
static int stressDock(){
    struct Sample{DWORD handles,gdi,user;};
    auto sample=[](){
        HANDLE proc=GetCurrentProcess();
        DWORD handles=0;GetProcessHandleCount(proc,&handles);
        return Sample{handles,GetGuiResources(proc,GR_GDIOBJECTS),GetGuiResources(proc,GR_USEROBJECTS)};
    };
    Sample warm{};
    constexpr int widths[]={120,132,139,140,171,172,187,188,218,320};
    int swaps=0,reorders=0,detaches=0,restarts=0,layouts=0,paints=0;
    ULONGLONG start=GetTickCount64(),worst=0;
    for(int round=0;round<12;++round){
        const UINT_PTR domain=GetTickCount64()*100000+GetCurrentProcessId()+round+1200;
        Dock* v[count]{};
        for(int i=0;i<count;++i){
            v[i]=host(i,domain);
            CHECK(v[i]&&v[i]->hiddenTest&&!IsWindowVisible(v[i]->root));
            CHECK(SetWindowPos(v[i]->root,nullptr,0,0,v[i]->px(1344),v[i]->px(784),
                SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE));
            if(i){v[i]->join(v[i-1]->root);pump();}
        }
        int selected=count-1;
        for(int step=0;step<60;++step){
            auto d=v[selected];
            if(step%4==0){
                d->configure((round+step/4)%3);pump();++layouts;
                if(!d->tabs()&&!d->compact()){
                    int width=widths[(round*5+step/12)%10];
                    d->start={0,0};d->dragWidth=d->inset;
                    d->finishResize(false,{d->px(width-d->dragWidth),0});pump();
                    CHECK(abs(d->inset-width)<=1);
                }
            }
            if(step%10==1){
                vector<DWORD> ids;
                for(auto& row:d->rows)ids.push_back(row.id);
                CHECK(ids.size()==count);
                auto point=[&](int i){
                    return d->tabs()?POINT{d->px(66+i*d->tabWidth()+30),d->px(24)}:
                        POINT{d->px(16),d->px(d->header+d->rowCenter(i))};
                };
                int from=(round+step/10)%count,to=(from+1+round%(count-1))%count;
                auto a=point(from),z=point(to);
                if(to==count-1){
                    if(d->tabs())z.x=d->px(d->width-110);
                    else z.y=d->px(d->height-d->rowStep()-8);
                }
                int part=d->partAt(a),up=d->partAt(z);
                CHECK(part==entry+from);
                CHECK(ClientToScreen(d->bar,&a)&&ClientToScreen(d->bar,&z));
                CHECK(!d->beginPress(part,a));
                d->track(z,nullptr);
                CHECK(d->sorting()&&d->dropIndex==to&&!d->detach);
                d->finish(false,z,up);pump();
                for(auto peer:v)CHECK(peer->rows[to].id==ids[from]&&peer->preferred==d->preferred);
                CHECK(!get(d->root,parked));
                ++reorders;
            }
            int target=(selected+1+(step+round)%(count-1))%count;
            if(step%12==2){
                v[target]->leave();pump();
                CHECK(!v[target]->shared()&&d->rows.size()==count-1);
                v[target]->join(d->root);pump();
                v[target]->choose(d->root,false);pump();
                CHECK(!get(d->root,parked));++detaches;
            }
            if(step%15==3){
                int i=(step/15)%2?target:selected;
                auto old=v[i]->root;
                CecDockUpdate(old,restarting);DestroyWindow(old);pump();
                v[i]=host(i,domain);CHECK(v[i]&&CecDockResuming(v[i]->root));
                CecDockReady(v[i]->root);pump();
                CHECK(!CecDockResuming(v[i]->root)&&!get(v[selected]->root,parked));
                d=v[selected];++restarts;
            }
            CecDockUpdate(v[target]->root,staged);pump();
            auto tick=GetTickCount64();
            d->choose(v[target]->root,false);pump();
            worst=std::max(worst,GetTickCount64()-tick);++swaps;
            selected=target;
            for(int i=0;i<count;++i){
                auto peer=v[i];
                CHECK(IsWindow(peer->root)&&!IsWindowVisible(peer->root));
                CHECK(bool(get(peer->root,parked))==(i!=selected));
                CHECK(peer->rows.size()==count&&!peer->slot.id);
            }
            auto activeDock=v[selected];
            RECT client{},area{};
            CHECK(activeDock->hasNavigation(activeDock->root));
            CHECK(GetClientRect(activeDock->root,&client)&&CecDockArea(activeDock->root,&area));
            CHECK(area.right==client.right&&area.bottom==client.bottom);
            CHECK(activeDock->tabs()?(area.left==0&&area.top==activeDock->px(48)):
                (area.top==0&&area.left==activeDock->px(activeDock->inset)));
            CHECK(get(activeDock->root,updating)==staged);
            CecDockUpdate(activeDock->root,idle);pump();
            if(step%3==0&&(activeDock->tabs()||activeDock->inset>=188)){
                CHECK(checkBetaRow(*activeDock)==0);++paints;
            }
        }
        HWND windows[count]{};
        for(int i=0;i<count;i++)windows[i]=v[i]->root;
        SendMessageW(windows[selected],WM_CLOSE,0,0);pump();
        for(auto h:windows)CHECK(!IsWindow(h));
        GdiFlush();
        auto s=sample();
        printf("round %d handles %lu GDI %lu USER %lu\n",round+1,s.handles,s.gdi,s.user);
        fflush(stdout);
        if(round==1)warm=s;
        if(round==11){
            CHECK(s.handles<=warm.handles+4);
            CHECK(s.gdi<=warm.gdi+2&&s.user<=warm.user+2);
        }
    }
    printf("PASS %d switches, %d layouts, %d reorders, %d detach/rejoin, %d restart handoffs, %d paint probes, %llu ms total, slowest hidden switch %llu ms\n",
        swaps,layouts,reorders,detaches,restarts,paints,GetTickCount64()-start,worst);
    return 0;
}
