// Native hidden windows, private layout and simulated setup completion only.
#include "../CECDock.cpp"
#include <cstdio>
using namespace cec;
using namespace cec::market;
#define CHECK(expr) do {if(!(expr)){std::fprintf(stderr,"Tray check failed at %d: %s\n",__LINE__,#expr);return 1;}}while(0)

static void pump(){
    MSG message{};
    for(int n=0;n<256&&PeekMessageW(&message,nullptr,0,0,PM_REMOVE);++n)
        DispatchMessageW(&message);
}
static int framePaints=0;
static thread_local RECT testDpiTarget{};
static void WINAPI recordOffer(HWND h){
    put(h,L"CEC.Test.OfferCount",get(h,L"CEC.Test.OfferCount")+1);
}
static LRESULT CALLBACK hostFrame(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR){
    if(msg==WM_DPICHANGED&&l){testDpiTarget=*reinterpret_cast<RECT*>(l);return 0;}
    if(msg==WM_NCPAINT){++framePaints;return 0;}
    if(msg==WM_NCCALCSIZE)return 0;
    return DefSubclassProc(h,msg,w,l);
}
static Dock* testHost(DWORD id,LPCWSTR title,UINT_PTR domain,bool withTray){
    auto h=CreateWindowExW(0,L"STATIC",title,WS_OVERLAPPEDWINDOW,
        0,0,1000,640,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    auto d=std::make_unique<Dock>();
    if(!h||!SetWindowSubclass(h,hostFrame,99,0)||!d->attach(h,id,domain)||
        (withTray&&!CecMarketplaceAttach(h)))return nullptr;
    return d.release();
}
static Dock* host(int index,UINT_PTR domain){
    return testHost(products[index].id,products[index].title,domain,true);
}
static int checkFrameJoin(){
    for(UINT dpi:{96u,120u,144u,168u,192u})for(int rail:{40,171,218,290,320})for(int viewport:{481,810,1080}){
        const int w=MulDiv(rail,dpi,96);
        const int cap=CecDockHeaderHeightAtDpi(MulDiv(viewport,dpi,96),MulDiv(686,dpi,96),dpi);
        const int y=cap-1;
        Bitmap bmp(w,cap+4,PixelFormat32bppRGB);
        {
            Graphics g(&bmp);
            g.Clear(Color(0,0,0));
            g.ScaleTransform(dpi/96.f,dpi/96.f);
            g.TranslateTransform(0,REAL(cap));
            g.SetClip(Rect(0,0,rail,4));
            style::frameJoin(g,w,cap);
        }
        Color c;
        for(int x=w-2;x<w;++x){
            CHECK(bmp.GetPixel(x,y-1,&c)==Ok&&c.GetValue()==0xff0e0e1c);
            for(int i=y;i<cap;++i)CHECK(bmp.GetPixel(x,i,&c)==Ok&&c.GetValue()==0xff302c47);
            CHECK(bmp.GetPixel(x,cap,&c)==Ok&&c.GetValue()==0xff080811);
        }
        CHECK(bmp.GetPixel(0,y,&c)==Ok&&c.GetR()>145);
        for(int x=1;x<w;++x){
            auto before=c;
            CHECK(bmp.GetPixel(x,y,&c)==Ok);
            CHECK(abs(c.GetR()-before.GetR())<=9&&abs(c.GetB()-before.GetB())<=9);
        }
    }
    puts("PASS shared header seam, 75 rail, viewport and DPI combinations");
    return 0;
}
// Inspect the actual navigation surface after the active host changes.
static int checkBetaRow(Dock& d){
    if(d.compact())return 0;
    RECT r{};
    CHECK(GetClientRect(d.bar,&r));
    HDC dc=CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),r.right,-r.bottom,1,32,BI_RGB};
    void* bits=nullptr;
    auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    CHECK(bitmap&&bits);
    auto old=SelectObject(dc,bitmap);
    d.paint(d.bar,dc);
    int sampled=0;
    for(int i=0;i<int(d.rows.size());++i){
        bool beta=d.rows[i].id==2;
        if(!beta&&d.rows[i].id!=1&&d.rows[i].id!=8)continue;
        int right=d.tabs()?66+(i+1)*d.tabWidth()-2:d.inset-2-d.railGap()*7/10;
        int mid=d.tabs()?27:d.header+d.rowCenter(i);
        auto color=GetPixel(dc,d.px(right-45),d.px(mid));
        CHECK(color!=CLR_INVALID);
        if(beta)CHECK(GetBValue(color)>GetRValue(color)+15);
        else CHECK(GetRValue(color)>GetBValue(color)+8);
        ++sampled;
    }
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
    CHECK(sampled==3);
    return 0;
}
// Every fixture title begins with Critical. Compare the actual leading glyphs
// across products so a width-dependent alias cannot slip back into the UI.
static int checkTitlePrefixes(Dock& d,LPCWSTR preview){
    RECT r{};CHECK(GetClientRect(d.bar,&r));
    // Optional fixture icon resources, never launch a product.
    for(auto& row:d.rows)if(!row.icon){
        auto file=L"icon-"+std::to_wstring(row.id)+L".exe";
        HICON icon=nullptr;
        if(ExtractIconExW(file.c_str(),0,&icon,nullptr,1)==1&&icon)row.icon=AppIcon(icon,DestroyIcon);
    }
    Bitmap bmp(r.right,r.bottom,PixelFormat32bppRGB);
    {Graphics g(&bmp);auto dc=g.GetHDC();d.paint(d.bar,dc);g.ReleaseHDC(dc);}
    CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    CHECK(bmp.Save(preview,&png)==Ok);
    // At fractional scale, separate rows can start on different subpixels.
    if(d.scale!=1.f||(!d.tabs()&&d.inset<140))return 0;
    vector<bool> first,spaced;
    for(int i=0;i<int(d.rows.size());++i){
        const int left=d.tabs()?66+i*d.tabWidth()+50:57;
        const int mid=d.tabs()?27:d.header+d.rowCenter(i);
        vector<bool> mask;
        for(int y=mid-10;y<mid+10;++y)for(int x=left;x<left+19;++x){
            Color c;
            CHECK(bmp.GetPixel(x,y,&c)==Ok);
            mask.push_back(c.GetG()>150);
        }
        CHECK(std::count(mask.begin(),mask.end(),true)>20);
        if(!i)first=mask;
        // GDI+ may shift letters within the final ellipsized word by a
        // pixel. CriticalRGB is one word, so compare its initial C only.
        if(d.rows[i].id!=1&&spaced.empty())spaced=mask;
        int changed=0;
        for(size_t j=0;j<first.size();++j){
            if(j%19<8)changed+=mask[j]!=first[j];
            else if(d.rows[i].id!=1)changed+=mask[j]!=spaced[j];
        }
        CHECK(changed<16);
    }
    return 0;
}
static int checkBadgeColors(Faces* faces){
    for(DWORD id:{1u,2u,5u,6u,7u,8u}){
        for(bool muted:{false,true}){
            Bitmap bmp(160,40,PixelFormat32bppRGB);
            {
                Graphics g(&bmp);
                g.Clear(Color(0,0,0));
                CHECK(style::channelSpace(g,id,0,20,113,faces,muted)==113);
                CHECK(style::channelSpace(g,id,0,20,114,faces,muted)==66);
                CHECK(style::channelSpace(g,id,0,20,92,faces,muted,22)==44);
                CHECK(style::channelSpace(g,id,0,20,121,faces,muted,23)==73);
                CHECK(style::channelSpace(g,id,0,20,160,faces,muted)==112);
            }
            int red=0,blue=0;
            for(int y=11;y<30;++y)for(int x=118;x<159;++x){
                Color c;
                CHECK(bmp.GetPixel(x,y,&c)==Ok);
                if(c.GetR()>red)red=c.GetR();
                if(c.GetB()>blue)blue=c.GetB();
            }
            if(id==2)CHECK(blue>red+30 && blue>(muted?140:200));
            else if(!muted)CHECK(red>blue+30 && red>200);
        }
    }
    return 0;
}
#include "stress.h"
#include "edge-cases.h"
#include "drawer-launch.h"
#include "input-regression.h"
#include "frame-handoff.h"
#include "placement.h"
static int queueCases(){
    for(int mode=0;mode<3;++mode){
        const auto domain=GetTickCount64()*100000+GetCurrentProcessId()+500+mode;
        auto a=host(0,domain),b=host(1,domain),c=host(2,domain);
        CHECK(a&&b&&c&&a->hiddenTest&&b->hiddenTest&&c->hiddenTest);
        b->join(a->root);pump();c->join(b->root);pump();c->configure(mode);pump();
        for(auto d:{a,b,c}){
            CHECK(!IsWindowVisible(d->root));
            CecDockBindOffer(d->root,recordOffer);CecDockUpdate(d->root,staged);
        }
        pump();
        auto click=[&](Dock* target){
            auto o=c->offerFor(target->root);
            c->releaseOffer(o,o);
        };
        auto hits=[](Dock* d){return get(d->root,L"CEC.Test.OfferCount");};
        // No message pump between presses. Only one release per offer.
        click(a);click(b);click(b);click(c);
        CHECK(c->pendingClicks.size()==3);
        pump();
        CHECK(c->pendingClicks.empty()&&hits(a)==1&&!hits(b)&&!hits(c));
        CHECK(b->queuedOffer&&c->queuedOffer);
        // A second press after delivery but before the host acknowledges
        // the same offer must not dispatch twice or displace another app.
        CHECK(get(a->root,dispatchUntil)>GetTickCount64());
        click(a);pump();
        CHECK(hits(a)==1&&!a->queuedOffer&&b->queuedOffer&&c->queuedOffer);
        CecDockUpdate(a->root,downloading);
        b->dispatchOffer();c->dispatchOffer();CHECK(!hits(b)&&!hits(c));
        CecDockUpdate(c->root,staged); // superseded while waiting
        CHECK(!c->queuedOffer);
        CecDockUpdate(a->root,idle);
        b->dispatchOffer();b->dispatchOffer();pump();
        CHECK(hits(b)==1&&!hits(c)&&!b->queuedOffer);
        CecDockUpdate(b->root,verifying);click(c);pump();CHECK(c->queuedOffer);
        CecDockUpdate(c->root,idle);CecDockUpdate(b->root,idle);
        c->dispatchOffer();CHECK(!hits(c));
        // A minimized owner wins over a posted switch and stays in its group.
        c->choose(a->root,false);
        SendMessageW(c->root,WM_SIZE,SIZE_MINIMIZED,0);pump();
        CHECK(Dock::minimized(c->root)&&get(a->root,parked)&&!get(c->root,parked));
        SendMessageW(c->root,WM_SIZE,SIZE_RESTORED,MAKELPARAM(1000,640));pump();
        CHECK(!Dock::minimized(c->root));
        auto normal=Dock::restoreBox(c->root,{0,0,1920,1080});
        CHECK(normal.right-normal.left==1000&&normal.bottom-normal.top==640);
        CecDockUpdate(c->root,verifying);pump();
        CHECK(c->cover&&c->covered());
        RECT r{};GetClientRect(c->cover,&r);
        CHECK(c->coverAction({r.right-c->px(55),c->px(24)})==SC_MINIMIZE);
        CHECK(c->coverAction({r.right-c->px(22),c->px(24)})==SC_MAXIMIZE);
        CHECK(!c->coverAction({r.right-1,c->px(24)}));
        CecDockUpdate(c->root,idle);pump();
        CHECK(!c->coverAction({r.right-c->px(22),c->px(24)}));
        SendMessageW(c->root,WM_SIZE,SIZE_MINIMIZED,0);
        CecDockUpdate(c->root,restarting);
        auto keeper=get(a->root,parked)?b:a;
        CHECK(Dock::minimized(keeper->root)&&!get(keeper->root,parked));
        DestroyWindow(c->root);pump();
        c=host(2,domain);CHECK(c&&CecDockResuming(c->root));
        CecDockReady(c->root);pump();
        CHECK(Dock::minimized(keeper->root)&&get(c->root,parked)&&!keeper->slot.id);
        SendMessageW(keeper->root,WM_SIZE,SIZE_RESTORED,MAKELPARAM(1000,640));pump();
        CHECK(!Dock::minimized(keeper->root)&&!get(keeper->root,parked));
        for(auto d:{a,b,c})DestroyWindow(d->root);
        pump();
    }
    puts("PASS rapid offers, duplicate and revoked clicks, minimize during switch, restore bounds and cover controls in all layouts");
    return 0;
}
#include "update-all.h"
#include "shared-updates.h"
#include "companions.h"
// A parked process may have last polled before a different set of apps
// was installed. Observe its state immediately, before pumping any timers.
static int inventoryCases(){
    int transitions=0;
    for(int mode:{0,1,2,4,6}){
        auto domain=fresh();
        vector<Dock*> group;
        for(int index:{0,1,2,5}){
            auto d=host(index,domain);CHECK(d);
            if(!group.empty()){d->join(group.back()->root);pump();}
            group.push_back(d);
        }
        auto current=group.back();
        current->configure(mode);pump();
        for(int pass=0;pass<3;++pass){
            if(pass==2){
                for(int index:{3,4}){
                    auto d=host(index,domain);CHECK(d);
                    d->join(current->root);pump();group.push_back(d);current=d;
                }
            }
            for(auto d:group){
                CHECK(d!=current&&get(d->root,parked));
                auto& tray=static_cast<Tray&>(*d->tray);
                tray.nextInventory=GetTickCount64()+30000;
                for(int i=0;i<count;++i){
                    tray.rows[i].state=(i==3||i==4)&&pass<2?State::installed:State::available;
                    tray.hidden[i]=false;
                }
                CHECK(WritePrivateProfileStringW(L"HiddenApps",products[3].key,pass==1?L"1":nullptr,d->store.c_str()));
                tray.arrange();
                CHECK(!tray.canInstall(5));
                current->choose(d->root,false);
                d->reconcile();
                CHECK(!get(d->root,parked)&&!IsWindowVisible(d->root));
                CHECK(tray.shortcuts.size()==size_t(2-pass));
                for(auto& item:tray.shortcuts){
                    CHECK(!item.installed&&tray.downloadable(item.part));
                    CHECK(item.id==products[4].id||(!pass&&item.id==products[3].id));
                }
                CHECK(!wcscmp(tray.catalogTitle(8),L"Critical Studio"));
                for(int i=0;i<count;++i){
                    bool missing=pass<2&&(i==3||i==4);
                    CHECK(tray.canInstall(i)==missing&&tray.canSelect(i)!=missing);
                }
                pump();current=d;++transitions;
                CHECK(!get(d->root,parked)&&tray.shortcuts.size()==size_t(2-pass));
            }
        }
        for(auto d:group)DestroyWindow(d->root);
        pump();
    }
    printf("PASS %d first-frame switches with two downloads, one hidden, then all six running\n",transitions);
    return 0;
}
int main(int argc,char** argv){
    CHECK(!checkMetrics());
    if(argc==2&&std::string(argv[1])=="--companions")return companionsTest();
    if(argc==2&&std::string(argv[1])=="--inventory")return inventoryCases();
    if(argc==2&&std::string(argv[1])=="--shared-updates")return sharedUpdates();
    if(argc==2&&std::string(argv[1])=="--update-all")return updateAllCases();
    if(argc==2&&std::string(argv[1])=="--isolated-placement")return isolatedPlacement();
    if(argc==2&&std::string(argv[1])=="--flash"){flashOnly=true;return isolatedPlacement();}
    if(argc==2&&std::string(argv[1])=="--queue")return queueCases();
    if(argc==2&&std::string(argv[1])=="--frame-handoff")return frameHandoff();
    if(argc==2&&std::string(argv[1])=="--edges")return edgeCases();
    if(argc==2&&std::string(argv[1])=="--drawer-launch")return drawerLaunch();
    if(argc==2&&std::string(argv[1])=="--input")return inputRegression();
    if(argc==2&&std::string(argv[1])=="--stress")return stressDock();
    if(argc==2&&std::string(argv[1])=="--overlap")return overlapRestarts(false);
    if(argc==2&&std::string(argv[1])=="--sequential")return overlapRestarts(true);
    CHECK(!inputRegression());
    CHECK(!companionsTest());
    CHECK(!drawerLaunch());
    CHECK(!wcscmp(style::productBadge(1),L"Alpha")&&!wcscmp(style::productBadge(2),L"Beta"));
    CHECK(!wcscmp(style::productBadge(5),L"Alpha")&&!wcscmp(style::productBadge(7),L"Alpha"));
    CHECK(!wcscmp(applicationsHeading(172),L"Applications"));
    CHECK(!wcscmp(applicationsHeading(171),L"App"));
    CHECK(!wcscmp(applicationsHeading(104),L"App")&&!*applicationsHeading(103));
    static_assert(count>=6); CHECK(style::productBadge(8)&&!wcscmp(style::productBadge(8),L"Alpha"));
    CHECK(!wcscmp(style::productBadge(6),L"Alpha"));
    for(auto& p:products){
        for(int space=66;space<=320;space++)
            CHECK(!wcscmp(style::navigationTitle(p.title,space),p.title));
        CHECK(!wcscmp(style::navigationTitle(p.title,65),p.title+(p.id==1?8:9)));
    }
    CHECK(!wcscmp(style::navigationTitle(L"Criticality",50),L"Criticality"));
    CHECK(!wcscmp(style::navigationTitle(L"Support",50),L"Support"));
    for(int first=0;first<count;++first){
        auto domain=GetTickCount64()*100000+GetCurrentProcessId()+first+500;
        Dock* v[count]{};
        for(int i=0;i<count;++i){v[i]=host(i,domain);CHECK(v[i]);}
        if(first==0){
            CHECK(checkFrameJoin()==0);
            CHECK(checkBadgeColors(v[0]->faces.get())==0);
        }
        CHECK(WritePrivateProfileStringW(L"Fixture",L"SidebarWidth",L"228",v[0]->store.c_str()));
        v[0]->configure(first%3);
        for(int i=1;i<count;++i){v[i]->join(v[0]->root);pump();v[i]->choose(v[0]->root,false);pump();}
        CHECK(!get(v[0]->root,parked)&&v[0]->rows.size()==count);
        auto key=get(v[0]->root,group);
        HWND windows[count]{};
        for(int i=0;i<count;++i)windows[i]=v[i]->root;
        // Reproduce the owner's ReadyCheck/Sound switch. Check the HWND
        // origin as well as the renderer rectangle, even while offscreen.
        const int dpi=GetDpiForWindow(windows[0]);
        auto pixels=[&](int dip){return MulDiv(dip,dpi,96);};
        CHECK(SetWindowPos(windows[0],nullptr,0,0,pixels(1344),pixels(784),
            SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE));
        pump();
        RECT outer{};CHECK(GetWindowRect(windows[0],&outer));
        if(first==0){
            auto& d=*v[0];
            const int saved=d.inset;
            for(int width:{132,140,144,170,188,218,228,320}){
                d.inset=width;d.size();
                CHECK(checkTitlePrefixes(d,(L"names-"+std::to_wstring(width)+L".png").c_str())==0);
            }
            d.inset=saved;d.size();pump();
        }
        if(first==1)CHECK(checkTitlePrefixes(*v[0],L"names-tabs.png")==0);
        for(int step=1;step<=count*2;++step){
            int index=step%count;
            v[(step-1)%count]->choose(windows[index],false);pump();
            HWND selected=windows[index];
            CHECK(!get(selected,parked)&&!IsWindowVisible(selected));
            RECT current{},client{},area{},bar{};
            CHECK(GetWindowRect(selected,&current)&&EqualRect(&outer,&current));
            CHECK(GetClientRect(selected,&client)&&CecDockArea(selected,&area));
            MapWindowPoints(selected,nullptr,reinterpret_cast<POINT*>(&client),2);
            CHECK(EqualRect(&current,&client));
            const int left=first%3==1?0:pixels(first%3==0?228:40);
            const int top=first%3==1?pixels(48):0;
            CHECK(area.left==left&&area.top==top&&area.right==pixels(1344)&&area.bottom==pixels(784));
            CHECK(GetWindowRect(v[index]->bar,&bar));
            CHECK(bar.left==outer.left&&bar.top==outer.top);
            CHECK(bar.right==(top?outer.right:outer.left+left)&&bar.bottom==(top?outer.top+top:outer.bottom));
            CHECK(checkBetaRow(*v[index])==0);
        }
        SendMessageW(windows[0],WM_SIZE,SIZE_MINIMIZED,0);
        SendMessageW(windows[0],WM_SHOWWINDOW,FALSE,0);pump();
        for(int i=1;i<count;++i){v[i]->reconcile();CHECK(get(windows[i],parked)&&v[i]->same(windows[0]));}
        SendMessageW(windows[0],WM_SIZE,SIZE_RESTORED,0);
        CHECK(!get(windows[0],minimizedGroup));
        SendMessageW(windows[0],WM_CLOSE,0,0);pump();
        for(auto h:windows)CHECK(!IsWindow(h));
        auto opener=host(first,domain);CHECK(opener&&get(opener->root,group)==key);
        auto& tray=static_cast<Tray&>(*opener->tray);
        CHECK(tray.testReopen.size()==count-1);
        for(int i=0;i<count;++i)if(i!=first){
            CHECK(std::count(tray.testReopen.begin(),tray.testReopen.end(),products[i].id)==1);
            auto peer=host(i,domain);CHECK(peer&&CecDockResuming(peer->root));
            CecDockReady(peer->root);pump();
            CHECK(get(peer->root,parked)&&peer->same(opener->root));
        }
        CHECK(opener->rows.size()==count&&!get(opener->root,parked));
        tray.openGroup();CHECK(tray.testReopen.size()==count-1);
        auto other=opener->peers().front();
        if(other==opener->root)other=opener->peers().back();
        attachedDock(other)->leave();pump();
        SendMessageW(opener->root,WM_CLOSE,0,0);pump();
        CHECK(IsWindow(other)&&!attachedDock(other)->shared());DestroyWindow(other);pump();
    }
    std::printf("PASS master frame geometry, %d hosts across sidebar, rail and tabs\n",count);
    std::printf("PASS Backgrounds stays blue and RGB stays pink across %d active apps in sidebar and tabs\n",count);
    std::printf("PASS %d-way close, single reopen plan, parked startup, minimize, restore and detached exclusion\n",count);
    for(int mode:{0,1,2}){
        auto domain=GetTickCount64()*100000+GetCurrentProcessId()+mode;
        auto a=host(0,domain),b=host(1,domain);
        CHECK(a&&b);
        a->configure(mode);a->join(b->root);pump();
        auto& t=static_cast<Tray&>(*a->tray);
        auto& second=static_cast<Tray&>(*b->tray);
        CHECK(a->rows.size()==2&&get(b->root,parked));
        auto key=get(a->root,group);
        if(!a->tabs()){
            int mid=a->rowCenter(2);
            CHECK(a->hit(true,16,mid)==shortcut+2);
            POINT first{a->px(16),a->px(a->header+a->rowCenter(0))};
            POINT shortcutPoint{first.x,a->px(a->header+mid)};
            POINT blank{first.x,a->px(a->height-a->rowStep()-10)};
            CHECK(ClientToScreen(a->bar,&first)&&ClientToScreen(a->bar,&shortcutPoint)&&ClientToScreen(a->bar,&blank));
            CHECK(!a->beginPress(entry,first));
            a->track(shortcutPoint,nullptr);
            CHECK(a->sorting()&&a->dropIndex==-1&&!a->dragOffset);
            a->track(blank,nullptr);
            CHECK(a->dropIndex==1);
            a->finish(true);
            CHECK(!t.open&&t.active<0&&t.shortcuts.front().part==shortcut+2);
            if(mode==0){
                const int cx=a->downloadX(t.shortcuts.front());
                CHECK(cx>=0&&a->hit(true,cx,mid)==downloadShortcut+2);
                auto point=POINT{a->px(cx),a->px(mid+a->header)};
                CHECK(a->partAt(point)==downloadShortcut+2);
                CHECK(a->partAt({a->body.left-2,point.y})==divider);
                a->beginPress(a->partAt(point),point);
                a->finish(true);
                CHECK(!t.open&&t.active<0);
                a->beginPress(a->partAt(point),point);
                a->finish(false,point,shortcut+2);
                CHECK(!t.open&&t.active<0);
                a->click(shortcut+2);
                CHECK(t.open&&t.active<0);
                t.toggle();
                t.pendingSetup=2;
                CHECK(a->hit(true,cx,mid)==shortcut+2);
                t.pendingSetup=-1;
                a->beginPress(a->partAt(point),point);
                a->finish(false,point,a->partAt(point));
                CHECK(t.open&&t.active==2&&t.rows[2].state==State::checking&&!t.process.h);
                t.event("downloading");
                CHECK(t.rows[2].state==State::downloading&&!t.canInstall(2));
                t.event("verifying");
                CHECK(t.rows[2].state==State::verifying);
                t.finish(State::failed,L"Offline");
                t.toggle();
                CHECK(a->hit(true,cx,mid)==downloadShortcut+2);
                t.shortcutAction(downloadShortcut+2,true);
                CHECK(t.hidden[2]&&t.active<0&&!t.open);
                t.setHidden(2,false);
                std::puts("PASS sidebar download target, single press, cancel, retry and right-click hide");
            }else CHECK(a->downloadX(t.shortcuts.front())<0);
            t.shortcutAction(shortcut+2,true);pump();
            CHECK(t.hidden[2]&&second.hidden[2]&&a->hit(true,16,mid)!=shortcut+2);
            CHECK(a->rows.size()==2&&a->same(b->root));
        }
        a->click(handle);
        CHECK(t.open&&t.canInstall(2));
        t.active=2;t.rows[2].state=State::setup;
        t.finish(State::failed,L"Setup cancelled");
        CHECK(t.opening<0&&t.canInstall(2)&&!t.process.h);
        // A failed cold launch must not leave a new layout behind.
        t.rows[2].state=State::installed;t.activate(2);
        CHECK(t.prepared&&t.opening==2);
        t.deadline=0;t.awaitWindow();
        Placement stale{};
        CHECK(!GetPrivateProfileStructW(L"Windows",std::to_wstring(products[2].id).c_str(),&stale,sizeof stale,a->store.c_str()));
        auto c=mode==1?host(2,domain):nullptr; // Setup can also start the app itself.
        t.active=2;t.rows[2].state=State::setup;
        if(mode==2)t.toggle(); // Drawer dismissed before the installer returned.
        t.finish(State::installed);
        CHECK(t.opening==2&&!t.hidden[2]&&!t.process.h);
        if(!c)c=host(2,domain);
        CHECK(c&&c->shared()==(mode!=1));
        if(mode==1)CHECK(get(a->root,invited)==(ULONG_PTR)c->root);
        t.awaitWindow();pump();t.awaitWindow();pump();
        CHECK(t.opening<0&&!t.open&&!get(a->root,invited));
        CHECK(c->rows.size()==3&&c->same(a->root)&&c->same(b->root));
        CHECK(get(c->root,group)==key&&!get(c->root,parked)&&c->mode==DWORD(mode));
        CHECK(get(a->root,parked)&&get(b->root,parked));
        CHECK(static_cast<Tray&>(*c->tray).shortcuts.size()==count-3);
        if constexpr(count>=4){
            auto fourth=host(3,domain);CHECK(fourth);
            fourth->join(c->root);pump();
            auto outline=CreateRectRgn(0,0,0,0),other=CreateRectRgn(0,0,0,0);
            CHECK(GetWindowRgn(fourth->root,outline)==COMPLEXREGION);
            auto prior=fourth;
            for(auto d:{a,b,c,fourth}){
                prior->choose(d->root,false);pump();
                CHECK(!get(d->root,parked)&&d->groupedFrame&&!IsWindowVisible(d->root));
                CHECK(GetWindowRgn(d->root,other)==COMPLEXREGION&&EqualRgn(outline,other));
                CHECK(GetWindowLongPtrW(d->root,GWL_STYLE)&WS_THICKFRAME);
                int before=framePaints;
                SendMessageW(d->root,WM_NCPAINT,1,0);
                CHECK(framePaints==before);
                for(int k=0;k<3;++k)CHECK(d->faces->available[k]&&!d->faces->names[k].empty()&&
                    d->faces->names[k]==a->faces->names[k]);
                CHECK(d->body.left==a->body.left&&d->body.top==a->body.top);
                prior=d;
            }
            DeleteObject(other);DeleteObject(outline);
            // Exercise the same protocol on all four IDs without any installer.
            for(auto d:{a,b,c,fourth}){
                CecDockBindOffer(d->root,recordOffer);
                CecDockUpdate(d->root,staged);
                auto staleOffer=fourth->offerFor(d->root);
                CHECK(staleOffer);
                CecDockUpdate(d->root,staged);
                auto current=fourth->offerFor(d->root);
                fourth->releaseOffer(staleOffer,current);pump();
                CHECK(!get(d->root,L"CEC.Test.OfferCount"));
                fourth->releaseOffer(current,current);pump();
                CHECK(get(d->root,L"CEC.Test.OfferCount")==1);
                for(auto phase:{downloading,verifying,idle}){
                    CecDockUpdate(d->root,phase);pump();
                    CHECK(!fourth->offerFor(d->root));
                }
            }
            CecDockUpdate(fourth->root,restarting);
            DestroyWindow(fourth->root);pump();
            auto selected=[&](){
                Dock* visible=nullptr;
                for(auto d:{a,b,c})if(!get(d->root,parked)){
                    if(visible)return static_cast<Dock*>(nullptr);
                    visible=d;
                }
                return visible;
            };
            auto cover=selected();
            CHECK(cover&&cover->showingSlot()&&cover->rows.size()==4);
            fourth=host(3,domain);
            CHECK(fourth&&CecDockResuming(fourth->root));
            auto next=cover==a?b:a;
            if(mode==1){
                cover->choose(next->root,false);pump();
                CHECK(selected()==next&&!next->showingSlot());
            }
            CecDockReady(fourth->root);pump();
            CHECK(fourth->rows.size()==4&&!CecDockResuming(fourth->root));
            CHECK(mode==1?(get(fourth->root,parked)&&selected()==next):
                          (!get(fourth->root,parked)&&!selected()));
            for(auto d:{a,b,c})CHECK(!d->slot.id&&d->rows.size()==4);
            fourth->leave();pump();
            int before=framePaints;
            SendMessageW(fourth->root,WM_NCPAINT,1,0);
            CHECK(!fourth->groupedFrame&&framePaints==before+1);
            DestroyWindow(fourth->root);pump();
            std::printf("PASS mode %d matching private fonts, outline, caption suppression, resize style and viewport across four hosts\n",mode);
        }
        for(auto d:{a,b,c})CHECK(!IsWindowVisible(d->root)&&!d->tray->open);
        CHECK(!GetCapture());
        for(auto d:{a,b,c})DestroyWindow(d->root);
        pump();
    }
    std::puts("PASS sidebar hide, shared preference, cancellation, delayed third app and group selection in sidebar, tabs and compact rail");
    return 0;
}
