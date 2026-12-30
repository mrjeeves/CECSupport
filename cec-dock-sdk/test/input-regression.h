// Compare actual hover pixels with hit testing after merging live rows and
// shortcuts. No system cursor movement or visible windows are involved.
static int verifyHover(Dock& dock,POINT point,int part){
 RECT bounds{};
 CHECK(GetClientRect(dock.bar,&bounds)&&bounds.right>0&&bounds.bottom>0);
 HDC dc=CreateCompatibleDC(nullptr);
 BITMAPINFO info{};
 info.bmiHeader={sizeof(BITMAPINFOHEADER),bounds.right,-bounds.bottom,1,32,BI_RGB};
 void* pixels=nullptr;
 auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
 CHECK(bitmap&&pixels);
 auto previous=SelectObject(dc,bitmap);
 auto paint=[&](int hover){
  dock.hot=hover;dock.paint(dock.bar,dc);GdiFlush();
  auto start=static_cast<DWORD*>(pixels);
  return vector<DWORD>(start,start+bounds.right*bounds.bottom);
 };
 auto before=paint(0),after=paint(part);
 dock.hot=0;
 SelectObject(dc,previous);DeleteObject(bitmap);DeleteDC(dc);
 int changed=0,top=bounds.bottom,bottom=-1;
 for(int y=0;y<bounds.bottom;++y)for(int x=0;x<dock.px(dock.inset)&&x<bounds.right;++x){
  auto k=y*bounds.right+x;
  if(!((before[k]^after[k])&0xffffff))continue;
  ++changed;top=std::min(top,y);bottom=std::max(bottom,y);
 }
 CHECK(changed>25&&top<point.y&&point.y<bottom);
 CHECK(dock.partAt({point.x,(top+bottom)/2})==part);
 return 0;
}
static int inputRegression(){
 const DWORD ids[]={1,2,6,7,5,8};
 // Exercise the live row and the installed shortcut at the same coordinates.
 for(DWORD mode:{0u,2u,4u,6u,1u})for(int n:{6,3}){
  if(mode==1&&n==3)continue; // Closed shortcuts live in the drawer in tabs-only mode.
  const auto domain=fresh();CHECK(domain>1);
  Dock* peers[6]{};
  for(int i=0;i<n;++i){
   auto d=peers[i]=testHost(ids[i],L"Test",domain,true);CHECK(d&&d->hiddenTest&&!IsWindowVisible(d->root));
   put(d->root,group,get(peers[0]->root,group));put(d->root,order,i+1);
   put(d->root,active,i?1:100);put(d->root,parked,i?1:0);
  }
  auto a=peers[0];a->mode=mode;a->saveMode();a->collect(false);
  auto& t=static_cast<Tray&>(*a->tray);
  for(int i=0;i<count;i++)t.rows[i].state=State::installed;
  a->preferred.assign(ids,ids+6);t.arrange();
  auto pos=[&](int i){
   if(a->tabs())return POINT{a->px(66+i*a->tabWidth()+a->tabWidth()/2),a->px(18)};
   return POINT{a->px(22),a->px(a->header+a->rowCenter(i))};
  };
  auto scr=[&](POINT p){ClientToScreen(a->bar,&p);return p;};
  CHECK(a->sideCount()==(a->tabs()?0:n)&&products[4].id==7);
  int hits=0;
  for(int i=0;i<6;i++){
   auto part=a->partAt(pos(i));
   if(part>=entry&&part-entry<n&&a->rows[part-entry].id==ids[i])hits++;
   else if(part>=shortcut&&part<shortcut+count&&products[part-shortcut].id==ids[i])hits++;
  }
  printf("live=%d staticCenters=%d/6\n",n,hits);CHECK(hits==6);
  CHECK(a->mode==mode);
  if(!a->tabs())for(int i=1;i<6;++i)CHECK(!verifyHover(*a,pos(i),a->partAt(pos(i))));
  const auto p=pos(3);const int id=a->partAt(p);
  for(UINT msg:{WM_CAPTURECHANGED,WM_CANCELMODE}){
   a->beginPress(id,scr(p));a->track(scr(pos(1)),nullptr);
   CHECK(a->moving);
   SendMessageW(a->bar,msg,0,0);
   CHECK(!a->pressed&&!a->dragged&&!a->moving);
   a->finish(false,scr(pos(1)),a->partAt(pos(1)));
   CHECK(!get(a->root,request)&&a->preferred[3]==7&&!t.open);
  }
  if(n==6){
   CHECK(id==entry+3&&a->rows[3].id==7);
   a->beginPress(id,scr(p));a->finish(false,scr(p),id);
   CHECK(get(a->root,request)==(UINT_PTR)peers[3]->root);put(a->root,request,0);
   for(int delta:{6,7,8}){
   a->beginPress(id,scr(p));auto drift=p;
   (a->tabs()?drift.y:drift.x)+=a->px(delta);
   a->track(scr(drift),nullptr,true);a->finish(false,scr(drift),a->partAt(drift));
   CHECK(get(a->root,request)==(UINT_PTR)peers[3]->root);
   printf("same-row %d DIP lateral drift selected=%llu\n",delta,(unsigned long long)get((HWND)get(a->root,request),identity));put(a->root,request,0);
    }
   a->beginPress(id,scr(p));CHECK(a->dragged==peers[3]->root);
   auto to=scr(pos(1));a->track(to,nullptr);
   CHECK(a->sorting()&&a->dropIndex==1);
   put(peers[1]->root,group,fresh());a->reconcile();
   CHECK(!a->pressed&&!a->moving&&!a->dragged);
   printf("removed earlier product while dragging pressed=%d sorting=%d moving=%d\n",a->pressed,int(a->sorting()),int(a->moving));
   a->finish(false,to,a->partAt(pos(1)));
   put(peers[1]->root,group,get(a->root,group));a->reconcile();
   CHECK(a->rows.size()==6&&a->rows[3].id==7&&a->partAt(p)==id);
   a->beginPress(id,scr(p));CHECK(a->dragged==peers[3]->root);
   // A different host left the group after down, before release.
   put(peers[1]->root,group,fresh());a->reconcile();
   CHECK(a->rows.size()==5&&a->rows[3].id==5);
   auto release=a->partAt(p);a->track(scr(p),nullptr,true);a->finish(false,scr(p),release);
   auto result=(HWND)get(a->root,request);
   CHECK(!result);
   printf("row4 pressed=7 releasedOver=5 dispatched=%llu wrongTarget=%d\n",(unsigned long long)get(result,identity),result&&result!=peers[3]->root);
  }else{
   CHECK(id==shortcut+4);
   printf("row4 part=%d shortcut-id=%lu\n",id,products[id-shortcut].id);
   a->beginPress(id,scr(p));a->track(scr(pos(1)),nullptr);
   CHECK(a->moving&&a->dropIndex==1);
   printf("fourth installed shortcut starts live drag=%d\n",int(a->moving));
   a->finish(false,scr(pos(1)),a->partAt(pos(1)));
   CHECK(a->preferred.size()==6&&a->preferred[1]==7&&a->partAt(pos(1))==id);
   CHECK(!verifyHover(*a,pos(1),id));
   CHECK(!verifyHover(*a,pos(3),a->partAt(pos(3))));
   a->beginPress(id,scr(pos(1)));a->track(scr(p),nullptr);
   a->finish(false,scr(p),a->partAt(p));
   CHECK(a->preferred[3]==7&&a->partAt(p)==id);
   // Only the merged list changes. Neither the live nor the closed list changes.
   a->beginPress(id,scr(p));a->track(scr(pos(1)),nullptr);
   CHECK(a->moving);
   std::swap(a->preferred[2],a->preferred[3]);
   a->finish(false,scr(pos(1)),a->partAt(pos(1)));
   CHECK(a->preferred[2]==7&&a->partAt(pos(2))==id);
   std::swap(a->preferred[2],a->preferred[3]);
   auto& other=static_cast<Tray&>(*peers[1]->tray);
   a->beginPress(id,scr(p));
   t.rows[4].state=State::available;t.arrange();
   a->finish(false,scr(p),a->partAt(p));
   CHECK(!t.open&&t.opening<0);
   t.rows[4].state=State::installed;t.arrange();
   CHECK(t.claimStart(5)==Tray::Claim::owned);
   auto& launch=t.startups[5];
   launch.process.h=CreateEventW(nullptr,TRUE,FALSE,nullptr);
   CHECK(launch.process.h);launch.until=GetTickCount64()+30000;
   CHECK(other.claimStart(5)==Tray::Claim::pending);
   SetEvent(launch.process.h);t.reapStarts();
   CHECK(other.claimStart(5)==Tray::Claim::owned);other.startups[5].clear();
   t.toggle();CHECK(t.open);
   for(int i=0;i<count;i++)t.rows[i].state=State::installed;
   t.arrange();
   POINT row{a->px(30),a->px(t.topOf(4)+22)};
   CHECK(t.hit(row)==Tray::select+4);
   t.activate(5);CHECK(t.opening==5);
   printf("drawer fourth row during another launch: selectable=%d\n",int(t.hit(row)==Tray::select+4));
   CHECK(t.hit(row)==Tray::select+4);
   t.beginPress(row);row.x+=a->px(8);t.endPress(row,false);
   CHECK(t.opening==4);
   t.stopOpening(true);
  }
  for(int i=n-1;i>=0;--i)DestroyWindow(peers[i]->root);
  pump();
 }
 printf("PASS row identity, cross-axis drift and interruption in five layouts, 48 hover probes, mixed ordering and startup across hosts\n");
 return 0;
}
