#include <thread>
// Real hidden windows, inert updates and simulated installations only.
static int companionsTest(){
    {
        const auto cold=host(5,fresh());
        CHECK(cold);
        auto& t=static_cast<Tray&>(*cold->tray);
        t.rows[2].state=State::installed; // fixture only, launchInstalled stays inert
        CHECK(!t.panel&&CecMarketplaceOpenInstalled(cold->root,5));
        CHECK(t.panel&&!t.open&&t.prepared&&t.opening==2&&t.active<0);
        CHECK(!CecMarketplaceOpenInstalled(cold->root,5)&&!CecMarketplaceOpenInstalled(cold->root,6));
        t.deadline=0;
        SendMessageW(t.panel,WM_TIMER,3,0);
        CHECK(!t.prepared&&t.opening<0&&!t.launchError.empty());
        Placement orphan{};
        CHECK(!GetPrivateProfileStructW(L"Windows",L"5",&orphan,sizeof orphan,cold->store.c_str()));
        CHECK(CecMarketplaceOpenInstalled(cold->root,5)&&t.launchError.empty());
        t.stopOpening(true);
        DestroyWindow(cold->root);pump();
    }
    const auto domain=fresh();
    auto sound=host(2,domain),studio=host(5,domain);
    CHECK(sound&&studio&&sound->appId==5&&studio->appId==8);
    const auto root=studio->root,peer=sound->root;
    auto& tray=static_cast<Tray&>(*studio->tray);
    auto open=[&](DWORD id){return CecMarketplaceOpenInstalled(root,id);};
    CHECK(!CecMarketplaceOpenInstalled(nullptr,5)&&CecMarketplaceInGroup(nullptr,5)==-1);
    CHECK(!CecMarketplaceOpenInstalled(studio->bar,5)&&CecMarketplaceInGroup(studio->bar,5)==-1);
    for(DWORD id:{0u,3u,4u,9u,~0u})CHECK(!open(id)&&CecMarketplaceInGroup(root,id)==-1);
    CHECK(!open(8)&&CecMarketplaceInGroup(root,5)==0);
    CHECK(!open(5)&&!tray.open&&!tray.panel&&tray.active<0&&tray.opening<0);
    studio->join(peer);pump();
    CHECK(CecMarketplaceInGroup(root,5)==1&&CecMarketplaceInGroup(root,6)==0);
    int status=0;BOOL accepted=TRUE;
    std::thread other([&]{status=CecMarketplaceInGroup(root,5);accepted=open(5);});
    other.join();CHECK(status==-1&&!accepted);
    EnableWindow(root,FALSE);CHECK(!open(5));EnableWindow(root,TRUE);
    studio->slot.id=5;CHECK(!open(5));studio->slot={};
    studio->handoff=true;CHECK(!open(5));studio->handoff=false;
    studio->closeRequested=true;CHECK(!open(5));studio->closeRequested=false;
    studio->moving=true;CHECK(!open(5));studio->moving=false;
    tray.active=0;CHECK(!open(5));tray.active=-1;
    tray.pendingSetup=0;CHECK(!open(5));tray.pendingSetup=-1;
    tray.opening=1;CHECK(!open(5)&&tray.opening==1);tray.opening=-1;
    CHECK(!tray.panel&&!get(root,parked));
    CecDockBindOffer(peer,recordOffer);CecDockUpdate(peer,staged);pump();
    for(int mode:{0,2,1,4,6}){
        studio->configure(mode);pump();
        CHECK(!open(6)&&!open(8));
        CHECK(open(5));pump();
        CHECK(get(root,parked)&&!get(peer,parked)&&tray.panel&&!tray.open);
        CHECK(!open(5)&&CecMarketplaceInGroup(peer,8)==1);
        CHECK(sound->offerFor(peer)&&!get(peer,L"CEC.Test.OfferCount"));
        CHECK(CecMarketplaceOpenInstalled(peer,8));pump();
        CHECK(!get(root,parked)&&get(peer,parked)&&!tray.prepared&&tray.opening<0);
        CHECK(studio->offerFor(peer)&&!get(peer,L"CEC.Test.OfferCount"));
    }
    tray.toggle();CHECK(tray.open&&!open(5));tray.toggle();
    EnableWindow(peer,FALSE);CHECK(!open(5)&&tray.opening<0);EnableWindow(peer,TRUE);
    DestroyWindow(peer);pump();tray.refresh();
    CHECK(CecMarketplaceInGroup(root,5)==0&&!open(5)&&tray.active<0&&tray.opening<0);
    DestroyWindow(root);pump();
    CHECK(CecMarketplaceInGroup(root,5)==-1&&!open(5));
    puts("PASS companion group query, launch guards, missing apps and five bidirectional layouts with retained offers");
    return 0;
}
