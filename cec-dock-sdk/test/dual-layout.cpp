// Private fixture. No live domain, inventory, input, show, network, or updater operations.
#include "../CECDock.cpp"
#include <cstdio>
#define CHECK(e) do{ if(!(e)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#e); return 1;} }while(0)
static cec::Dock* host(int id,UINT_PTR domain) {
 auto root=CreateWindowExW(WS_EX_NOACTIVATE,L"STATIC",id==3?L"AllMyStuff":L"Critical Support",
    WS_POPUP,0,0,1080,686,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
 if(!root||domain<=1||IsWindowVisible(root))return nullptr;
 auto icon=CopyIcon(LoadIconW(nullptr,IDI_APPLICATION));
 if(!icon)return nullptr;
 SendMessageW(root,WM_SETICON,ICON_BIG,(LPARAM)icon);
 auto d=std::make_unique<cec::Dock>();
 if(!d->attach(root,id,domain))return nullptr;
 return d.release();
}
static void closeHost(cec::Dock* d){
 auto h=d->root;
 auto icon=(HICON)SendMessageW(h,WM_SETICON,ICON_BIG,0);
 DestroyWindow(h);
 if(icon)DestroyIcon(icon);
}
static POINT screen(cec::Dock* d,POINT p){ClientToScreen(d->bar,&p);return p;}
static bool dragRow(cec::Dock* d,POINT start,POINT end,bool cancel=false){
  int id=d->partAt(start);
  if(id<cec::entry)return false;
  auto at=screen(d,end);
  d->beginPress(id,screen(d,start));
  d->track(at,nullptr);
  bool transfer=d->crossing&&d->dropIndex>=0;
  d->finish(cancel,at,d->partAt(end));
  return transfer;
}
static int bothTest(int id){
 auto domain=cec::fresh();
 auto a=host(id,domain),b=host(7-id,domain);
 CHECK(a&&b);
 a->configure(0);a->join(b->root);b->reconcile();
 a->click(cec::both);b->reconcile();
 CHECK(a->mixed()&&a->topCount()==1&&a->sideCount()==1);
 CHECK(b->mixed()&&b->sideCount()==1&&b->topCount()==1);
 CHECK(a->rows[0].root==b->root&&a->rows[1].root==a->root);
 RECT area{};CHECK(CecDockArea(a->root,&area)&&area.top==a->px(48)&&area.left==a->px(218));
 HRGN region=CreateRectRgn(0,0,0,0);
 CHECK(GetWindowRgn(a->bar,region)==COMPLEXREGION);
 CHECK(PtInRegion(region,400,20)&&PtInRegion(region,20,200)&&!PtInRegion(region,400,200));
 DeleteObject(region);
 CHECK(a->partAt({a->body.left-2,165})==cec::divider);
 CHECK(a->partAt({a->body.left-2,24})==cec::entry+1);
 CHECK(a->partAt({600,250})==0);
 CHECK(a->partAt({15,22})==cec::handle&&a->partAt({1020,22})==cec::settings);
 CHECK(a->frameHit({0,300})==HTLEFT);
 POINT side{a->px(85),a->px(a->header+a->rowCenter(0))};
 POINT tab{a->px(114),a->px(24)},tail{a->px(370),a->px(24)};
 auto selected=cec::get(a->root,cec::active);
 CHECK(dragRow(a,side,tail,true)&&a->sideCount()==1);
 CHECK(!dragRow(a,side,{1020,24})&&a->sideCount()==1);
 CHECK(dragRow(a,side,tail));
 CHECK(a->sideCount()==0&&a->topCount()==2&&a->rows[0].root==a->root);
 CHECK(a->body.top&&a->body.left&&!cec::get(a->root,cec::parked));
 b->reconcile();CHECK(b->topCount()==2&&b->sideCount()==0);
 CHECK(dragRow(a,tab,side)&&a->topCount()==1&&a->sideCount()==1);
 CHECK(a->rows[0].root==a->root&&a->rows[1].root==b->root);
 CHECK(cec::get(a->root,cec::active)==selected&&cec::get(b->root,cec::parked));
 CHECK(dragRow(a,tab,side)&&!a->topCount()&&a->sideCount()==2);
 CHECK(a->body.top==a->px(48)&&a->body.left==a->px(218));
 CHECK(dragRow(a,side,tab)&&a->sideCount()==1&&a->topCount()==1);
 a->click(cec::fold);CHECK(a->body.left==a->px(40)&&a->body.top==a->px(48));
 a->click(cec::fold);CHECK(a->body.left==a->px(218));
 a->click(cec::top);CHECK(!a->mixed()&&!a->body.left&&a->body.top==a->px(48));
 a->click(cec::left);CHECK(!a->body.top&&a->body.left==a->px(218));
 a->click(cec::both);CHECK(a->topCount()==1&&a->sideCount()==1);
 auto rootId=cec::get(a->root,cec::identity);
 auto part=a->rows[0].root==a->root?side:tab;
 auto before=a->box(a->root);
 auto awayPoint=screen(a,{450,360});
 a->beginPress(a->partAt(part),screen(a,part));a->track(awayPoint,nullptr);
 CHECK(a->detach&&a->floating.source==a->root);
 auto moved=a->box(a->root);CHECK(!EqualRect(&before,&moved));
 a->finish(true,awayPoint);b->reconcile();a->reconcile();
 CHECK(a->same(b->root)&&a->topCount()==1&&a->sideCount()==1);
 CHECK(cec::get(a->root,cec::identity)==rootId);
 a->beginPress(a->partAt(part),screen(a,part));a->track(awayPoint,nullptr);a->finish(false,awayPoint);
 b->reconcile();CHECK(!a->shared()&&!b->shared());
 CHECK(!IsWindowVisible(a->root)&&!IsWindowVisible(b->root));
 a->joinAt(b->root,cec::top);b->reconcile();CHECK(a->mixed()&&a->savedTop(id)&&a->shared());
 a->leave();b->reconcile();CHECK(!a->body.left&&!a->body.top&&!a->shapedBar);
 closeHost(a);closeHost(b);
 printf("PASS host=%d mixed drag, empty strips, cancel, selection, hit tests, clip, rail, modes, pull-out, restore, rejoin\n",id);
 return 0;
}
static int pathsTest(){
 const auto domain=cec::fresh();
 auto a=host(3,domain),b=host(4,domain),c=host(1,domain),d=host(2,domain);
 CHECK(a&&b&&c&&d);
 a->configure(0);
 c->join(d->root);d->reconcile();
 b->join(c->root);d->reconcile();c->reconcile();
 a->join(b->root);b->reconcile();c->reconcile();d->reconcile();
 a->click(cec::both);
 CHECK(a->sideCount()==3&&a->topCount()==1);
 auto row=[&](int i){return POINT{a->px(82),a->px(a->header+a->rowCenter(i))};};
 auto tab=[&](int i){return POINT{a->px(100+i*a->tabWidth()),a->px(25)};};
 auto drag=[&](POINT start,POINT end,bool cancel=false){
    int part=a->partAt(start);if(part<cec::entry)return false;
    a->beginPress(part,screen(a,start));
    for(int i=1;i<=36;i++){
        POINT mid{start.x+(end.x-start.x)*i/36,start.y+(end.y-start.y)*i/36};
        a->track(screen(a,mid),nullptr,i==36);
        if(a->detach){a->finish(true,screen(a,mid));return false;}
    }
    a->finish(cancel,screen(a,end),a->partAt(end));return true;
 };
 auto selected=cec::get(a->root,cec::active);
 auto last=a->rows[2].root;
 CHECK(drag(row(2),{780,24}));
 CHECK(a->sideCount()==2&&a->topCount()==2&&a->rows.back().root==last);
 CHECK(drag(tab(1),row(0),true)&&a->topCount()==2);
 CHECK(drag(tab(1),row(0))&&a->topCount()==1&&a->rows[0].root==last);
 CHECK(drag(row(0),row(2))&&a->rows[2].root==last);
 CHECK(drag(row(2),{720,24})&&a->rows.back().root==last);
 CHECK(drag(tab(1),tab(0))&&a->rows[2].root==last);
 CHECK(cec::get(a->root,cec::active)==selected&&!cec::get(a->root,cec::parked));
 for(auto peer:{b,c,d}){
    peer->reconcile();CHECK(peer->sideCount()==2&&peer->topCount()==2);
    for(int i=0;i<4;i++)CHECK(peer->rows[i].root==a->rows[i].root);
 }
 auto ids=a->rows;
 a->click(cec::entry+2);for(auto peer:{b,c,d})peer->reconcile();a->reconcile();
 CHECK(cec::get(a->root,cec::parked)&&!cec::get(last,cec::parked));
 for(auto peer:{a,b,c,d}){
    CHECK(!IsWindowVisible(peer->root));
    for(int i=0;i<4;i++)CHECK(peer->rows[i].root==ids[i].root);
 }
 for(auto peer:{a,b,c,d})closeHost(peer);
 puts("PASS four apps, 36-step diagonal moves both ways, same-strip reorder, cancel, selection and peer order");
 return 0;
}
static int drawerTest(){
 auto domain=cec::fresh();
 auto a=host(1,domain),b=host(2,domain);
 CHECK(a&&b&&CecMarketplaceAttach(a->root)&&CecMarketplaceAttach(b->root));
 a->configure(0);a->join(b->root);b->reconcile();
 a->click(cec::both);b->reconcile();
 CHECK(a->topCount()==1&&a->sideCount()==1);
 CHECK(!a->tray->shortcuts.empty());
 auto side=[&](int i){return POINT{a->px(48),a->px(a->header+a->rowCenter(i))};};
 POINT tab{110,25},end{400,21};
 auto before=a->partAt(side(1));CHECK(before>=cec::shortcut&&before<cec::entry);
 CHECK(!dragRow(a,tab,side(1))&&a->sideCount()==1);
 CHECK(dragRow(a,side(0),end)&&a->sideCount()==0);
 CHECK(a->partAt(side(0))==0&&a->partAt(side(1))==before);
 CHECK(dragRow(a,tab,side(0))&&a->sideCount()==1&&a->topCount()==1);
 CHECK(a->partAt(side(1))==before);
 CHECK(!a->tray->open&&!b->tray->open);
 CHECK(!IsWindowVisible(a->root)&&!IsWindowVisible(b->root));
 closeHost(a);closeHost(b);
 puts("PASS registered host shortcuts stay separate, empty sidebar accepts tabs without triggering a shortcut");
 return 0;
}
int main(){ CHECK(!drawerTest());CHECK(!pathsTest());CHECK(!bothTest(3));CHECK(!bothTest(4));
 for(int id:{3,4})for(int mode:{0,2,1,4,6})for(int scenario:{0,1,2}){
   auto domain=cec::fresh();
   auto a=host(id,domain), b=host(7-id,domain);
   CHECK(a&&b&&a->ownIcon&&b->ownIcon);
   RECT area{};
   CHECK(CecDockArea(a->root,&area)&&!area.left&&!area.top);
   a->configure(mode);a->join(b->root);b->reconcile();
   CHECK(a->shared()&&b->shared()&&cec::get(b->root,cec::parked));
   CHECK(CecDockArea(a->root,&area));
   CHECK(mode>=4 ? (area.top==a->px(48)&&area.left==a->px(mode==6?40:218)) : mode==1 ? (area.top>0&&!area.left) : (!area.top&&area.left==a->px(mode==2?40:218)));
   CHECK(!a->tray&&!b->tray);
   CHECK(!IsWindowVisible(a->root)&&!IsWindowVisible(b->root));
   for(int i=0;i<3;++i){
     a->choose(b->root,false);b->reconcile();a->reconcile();
     CHECK(cec::get(a->root,cec::parked));
     // Only the native reveal notification. Never show or request desktop focus.
     SendMessageW(a->root,WM_SHOWWINDOW,TRUE,0);b->reconcile();
     CHECK(!cec::get(a->root,cec::parked)&&cec::get(b->root,cec::parked)&&a->same(b->root));
   }
   for(UINT state:{1,0,2,3,0,2}){
     CecDockUpdate(a->root,state);CHECK(cec::get(a->root,cec::updating)==state);
     CHECK(!cec::get(a->root,cec::offerKey)&&!b->reserved(id));
   }
   if(scenario==1){
     a->choose(b->root,false);b->reconcile();a->reconcile();
     CHECK(cec::get(a->root,cec::parked));
   }
   CecDockUpdate(a->root,4);CHECK(b->reserved(id));
   CHECK(b->showingSlot()==(scenario!=1));
   closeHost(a);b->reconcile();
   auto replacement=host(id,domain);
   CHECK(replacement&&CecDockResuming(replacement->root));
   CHECK(!cec::get(replacement->root,cec::mark)&&!IsWindowVisible(replacement->root));
   if(scenario==2){
      for(int i=0;i<int(b->rows.size());++i)if(b->rows[i].root==b->root)b->click(cec::entry+i);
      CHECK(!b->showingSlot());
   }
   CecDockReady(replacement->root);b->reconcile();replacement->reconcile();
   CHECK(!CecDockResuming(replacement->root)&&replacement->same(b->root)&&!b->reserved(id));
   CHECK(!IsWindowVisible(replacement->root)&&!IsWindowVisible(b->root));
   CHECK(bool(cec::get(replacement->root,cec::parked))==(scenario!=0));
   replacement->leave();b->reconcile();
   CHECK(!replacement->shared()&&!b->shared());
   closeHost(replacement);closeHost(b);
   std::printf("PASS host=%d mode=%d scenario=%d geometry, reveal, state changes, cancellation, restart, detach\n",id,mode,scenario);
 }
}
