#pragma once
// Included by CECDock.cpp in participating builds. Only the owning launcher
// opts in. No public install method, shell protocol or peer command.
#include <msi.h>
#include <bcrypt.h>
#pragma comment(lib,"bcrypt.lib")
#include <filesystem>
#include <iterator>
#include "CECCatalog.h"
#pragma comment(lib,"msi.lib")

namespace cec::market {
namespace fs=std::filesystem;
constexpr int count=int(std::size(products));
// Support can host the drawer without becoming an MSI product, taking an
// update channel, or granting its peers permission to start a setup.
constexpr DWORD supportHost=4;
enum class State {available,installed,unknown,checking,downloading,verifying,setup,failed};
struct RowState { State state=State::available; wstring error; };
static State inventory(const Product& p){
    if(!p.upgrade)return State::unknown;
    wchar_t code[39]{};
    for(DWORD i=0;;++i){
        auto result=MsiEnumRelatedProductsW(p.upgrade,0,i,code);
        if(result==ERROR_NO_MORE_ITEMS)return State::available;
        if(result!=ERROR_SUCCESS)return State::unknown;
        auto status=MsiQueryProductStateW(code);
        if(status==INSTALLSTATE_DEFAULT)return State::installed;
        if(status<0)return State::unknown;
    }
}
struct Resource {
    HANDLE h=nullptr;
    Resource()=default;
    Resource(const Resource&)=delete;
    void clear(){if(h&&h!=INVALID_HANDLE_VALUE)CloseHandle(h);h=nullptr;}
    ~Resource(){clear();}
};
// Recheck the exact bytes at the native host's known path. Keep the handle
// open without write/delete sharing through the interactive MSI handoff.
static bool lockPackage(HANDLE& file,const fs::path& path,const std::string& digest){
    if(digest.size()!=64)return false;
    file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                     FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    BY_HANDLE_FILE_INFORMATION info{};
    if(file==INVALID_HANDLE_VALUE||!GetFileInformationByHandle(file,&info)||
       (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||info.nFileSizeHigh||
       !info.nFileSizeLow||info.nFileSizeLow>268435456)return false;
    BCRYPT_HASH_HANDLE hash{};
    if(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE,&hash,nullptr,0,nullptr,0,0)<0)return false;
    vector<BYTE> buf(65536);
    BYTE sum[32]{};DWORD remaining=info.nFileSizeLow,read=0;
    while(remaining&&ReadFile(file,buf.data(),std::min(remaining,65536UL),&read,nullptr)&&read){
        if(BCryptHashData(hash,buf.data(),read,0)<0)break;
        remaining-=read;
    }
    bool ok=!remaining&&BCryptFinishHash(hash,sum,sizeof(sum),0)>=0;
    BCryptDestroyHash(hash);
    constexpr char digits[]="0123456789abcdef";
    for(int i=0;i<32&&ok;++i)ok=digest[2*i]==digits[sum[i]>>4]&&digest[2*i+1]==digits[sum[i]&15];
    return ok;
}
struct Tray final:LocalTray {
    Dock& dock;
    static constexpr int slots=count+catalog::capacity;
    RowState rows[slots];
    int active=-1,hot=0,down=0,keyFocus=1,details=-1,opening=-1;
    static constexpr int closeId=1,layoutId=2,first=3,learn=first+slots,select=learn+slots,update=select+slots;
    static constexpr int show=update+slots,allId=show+slots;
    Dock::UpdateFrame updateFrame;
    Dock::Offer heldOffer;
    POINT pressPoint{};
    bool sorting=false;
    int destination=-1,offsetY=0;
    AppIcon icons[count];
    ULONGLONG deadline=0;
    wstring launchError;
    int attention=-1;
    // Retain only a bounded, non-blocking startup watch per installed product.
    // A -> B -> A can resume waiting for A without launching another copy.
    struct Startup {
        Resource process,gate;
        ULONGLONG until=0;
        void clear(){process.clear();gate.clear();until=0;}
    };
    Startup startups[count];
    bool starting(int i){
        auto& s=startups[i];
        if(!s.process.h)return false;
        if(GetTickCount64()<s.until&&WaitForSingleObject(s.process.h,0)==WAIT_TIMEOUT)return true;
        s.clear();
        return false;
    }
    // The same product can be requested by two hosts before its HWND has
    // joined. Claim the launch across the session without waiting on a UI thread.
    enum class Claim { owned, pending, failed };
    Claim claimStart(int i){
        auto& s=startups[i];
        if(starting(i))return Claim::pending;
        auto name=L"Local\\CEC.Workspace.1.Start."+std::to_wstring(dock.domain)+L"."+std::to_wstring(products[i].id);
        HANDLE gate=CreateMutexW(nullptr,FALSE,name.c_str());
        if(!gate)return Claim::failed;
        if(GetLastError()==ERROR_ALREADY_EXISTS){CloseHandle(gate);return Claim::pending;}
        s.gate.h=gate;
        return Claim::owned;
    }
    void reapStarts()override{
        bool busy=false;
        for(int i=0;i<count;++i)if(starting(i)){
            if(live(i))startups[i].clear();
            else busy=true;
        }
        if(!busy)KillTimer(dock.bar,startupPoll);
    }
    bool closing(DWORD id)const{
        // peers() intentionally excludes these windows during WM_CLOSE.
        struct Search { UINT_PTR domain; DWORD id; bool found=false; } match{dock.domain,id};
        EnumWindows([](HWND h,LPARAM arg)->BOOL{
            auto& m=*reinterpret_cast<Search*>(arg);
            if(get(h,closingDomain)!=m.domain||get(h,identity)!=m.id)return TRUE;
            m.found=true;
            return FALSE;
        },reinterpret_cast<LPARAM>(&match));
        return match.found;
    }
    Resource process,pipe,guard,package;
    HWND previousFocus=nullptr;
    fs::path local,base;
#ifdef CEC_EMBEDDED_SUPPORT
    fs::path supportWorker;
#endif
    std::string pending,digest;
    wstring verified;
    bool installedHost=false;
    catalog::List entries;
    vector<int> shown;
    int scroll=0;
    std::shared_ptr<catalog::Job> job;
    ULONGLONG nextFetch=0;
    bool usedCache=false;
    ULONGLONG nextInventory=0;
    bool hidden[count]{};
    static_assert(shortcut+count<=downloadShortcut&&downloadShortcut+count<=entry);
    explicit Tray(Dock& d):dock(d){arrange();}
    const catalog::Entry* metadata(int i)const{
        if(i>=count)return &entries[i-count];
        for(const auto& e:entries)if(e.key==products[i].key)return &e;
        return nullptr;
    }
    LPCWSTR catalogTitle(DWORD id)const override{
        for(int i=0;i<count;++i)if(products[i].id==id){
            if(products[i].builtInListing)return products[i].title;
            auto e=metadata(i);return e?e->title.c_str():nullptr;
        }
        return nullptr;
    }
    void refreshOwners()override{
        if(!installedHost&&!dock.hiddenTest)return;
        if(std::none_of(shortcuts.begin(),shortcuts.end(),[](const Shortcut& s){return s.installed;}))return;
        const auto running=dock.peers(true);
        for(auto& link:shortcuts)if(link.installed){
            link.owner=nullptr;
            for(auto h:running)if(get(h,identity)==link.id&&!get(h,dismissing)){
                // Never pick an arbitrary instance by desktop Z order.
                if(link.owner){link.owner=nullptr;break;}
                link.owner=h;
            }
        }
    }
    void buildShortcuts(){
        shortcuts.clear();
        for(int i:shown){
            if(i>=count||products[i].id==dock.appId||dock.reserved(products[i].id)||live(i))continue;
            bool installed=rows[i].state==State::installed;
            if(!installed&&hidden[i])continue;
            auto title=catalogTitle(products[i].id);
            shortcuts.push_back({shortcut+i,products[i].id,title?title:products[i].title,icons[i],installed});
        }
        refreshOwners();
    }
    void readHidden(){
        for(int i=0;i<count;++i)
            hidden[i]=!dock.store.empty()&&GetPrivateProfileIntW(L"HiddenApps",products[i].key,0,dock.store.c_str())==1;
    }
    void setHidden(int i,bool value){
        if(i<0||i>=count||hidden[i]==value||dock.store.empty())return;
        if(!WritePrivateProfileStringW(L"HiddenApps",products[i].key,value?L"1":nullptr,dock.store.c_str()))return;
        hidden[i]=value;dock.hot=0;buildShortcuts();dock.repaint();
        if(open)InvalidateRect(panel,nullptr,FALSE);
        for(auto h:dock.peers(true))if(h!=dock.root)PostMessageW(h,changed,4,0);
    }
    bool downloadable(int part)const override{
        const int i=part-shortcut;
        return canInstall(i)&&!hidden[i]&&products[i].id!=dock.appId;
    }
    void shortcutAction(int part,bool hide)override{
        const bool arrow=part>=downloadShortcut;
        const int i=part-(arrow?downloadShortcut:shortcut);
        if(i<0||i>=count||dock.covered()||open||!dock.shared()||dock.tabs()||live(i)||
           dock.reserved(products[i].id)||get(dock.root,parked))return;
        if(hide){
            if(i!=active&&rows[i].state!=State::installed)setHidden(i,true);
            return;
        }
        if(arrow&&!downloadable(shortcut+i))return;
        toggle();
        if(!open)return;
        if(arrow){
            // Opening refreshes inventory. A stale arrow must never launch an app.
            if(!downloadable(shortcut+i))return;
            keyFocus=first+i;revealFocus();
            action(first+i);
            InvalidateRect(panel,nullptr,FALSE);
            return;
        }
        if(canSelect(i)){activate(i);return;}
        keyFocus=canInstall(i)?first+i:learn+i;
        revealFocus();InvalidateRect(panel,nullptr,FALSE);
    }
    void prepareSwitch()override{
        readHidden();
        // Use the shared, bounded local cache during handoff. Network fetches
        // stay on the existing worker. Never change a pending action's target.
        if(installedHost&&!dock.hiddenTest&&!open&&active<0&&opening<0){
            ULONGLONG age=0;
            auto cached=catalog::parse(catalog::read(local/L"CEC Workspace"/L"apps-v1.json",age));
            if(!cached.empty())entries=std::move(cached);
        }
        // A foreground poll can still be 30 seconds away. Recheck closed
        // products now, using the same local MSI identities as the drawer.
        refresh(true);
    }
    void syncSidebar(bool force=false)override{
        if(force){
            for(int i=0;i<count;++i)if(startups[i].process.h&&live(i))startups[i].clear();
            buildShortcuts();
        }
        if(!dock.shared()||dock.tabs()||get(dock.root,parked)||IsIconic(dock.root))return;
        if(GetTickCount64()>=nextInventory)refresh();
    }
    void arrange(){
        shown.clear();
        for(int j=0;j<int(entries.size());++j){
            int i=0;
            while(i<count&&entries[j].key!=products[i].key)++i;
            shown.push_back(i<count?i:count+j);
        }
        // An edited catalog must never strand an installed app or an active setup.
        for(int i=0;i<count;++i)if(entries.empty()||products[i].id==dock.appId||
            products[i].builtInListing||rows[i].state==State::installed||i==active||live(i)){
            if(std::find(shown.begin(),shown.end(),i)==shown.end())shown.push_back(i);
        }
        dock.arrangeById(shown,[](int i)->DWORD{return i<count?products[i].id:0;});
        buildShortcuts();
    }
    void orderChanged()override{
        if(down)endPress({},true);
        readHidden();arrange();hot=0;
        if(open)InvalidateRect(panel,nullptr,FALSE);
    }
    void apply(const catalog::List& list){
        if(list.empty()||std::equal(list.begin(),list.end(),entries.begin(),entries.end(),
           [](const catalog::Entry& a,const catalog::Entry& b){
               return a.key==b.key&&a.page==b.page&&a.title==b.title&&a.about==b.about;
           }))return;
        if(down)endPress({},true);
        entries=list;arrange();scroll=0;details=-1;down=hot=0;keyFocus=closeId;
        if(open)InvalidateRect(panel,nullptr,FALSE);
        InvalidateRect(dock.bar,nullptr,FALSE);
    }
    void requestCatalog()override{
        if(!installedHost||dock.hiddenTest||job||GetTickCount64()<nextFetch||
           (!open&&!dock.shared())||get(dock.root,parked)||IsIconic(dock.root)||!IsWindowVisible(dock.root))return;
        nextFetch=GetTickCount64()+5*60000;
        usedCache=false;job=catalog::start(local);
        if(job&&!SetTimer(dock.bar,catalogPoll,150,nullptr))job.reset();
    }
    void receiveCatalog()override{
        if(!job){KillTimer(dock.bar,catalogPoll);return;}
        // Don't replace any target while a press, details view or install is in progress.
        if(open&&(down||details>=0||active>=0||opening>=0)){
            SetTimer(dock.bar,catalogPoll,1500,nullptr);return;
        }
        if(job->done){
            if(!job->online.empty())apply(job->online);
            else if(!usedCache)apply(job->cached);
            auto delay=UINT(std::max<ULONGLONG>(1000,job->retry));
            nextFetch=GetTickCount64()+delay;
            KillTimer(dock.bar,catalogPoll);job.reset();
        }else if(job->loaded&&!usedCache){apply(job->cached);usedCache=true;}
    }
    bool hasOtherProducts()const override{
        return std::any_of(shown.begin(),shown.end(),[&](int i){
            if(i>=count)return true;
            const auto& p=products[i];
            return p.id!=dock.appId&&!dock.reserved(p.id)&&
                std::none_of(dock.rows.begin(),dock.rows.end(),[&](const Row& row){return row.id==p.id;});
        });
    }
    ~Tray()override{
        put(dock.root,invited,0);
        // No setup handoff after app exit. Leave any already-running MSI alone.
        if(panel)DestroyWindow(panel);
    }
    bool init(){
        readHidden();arrange();
        if(!dock.hiddenTest){
            PWSTR raw=nullptr;
            if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&raw))){
                local=raw;CoTaskMemFree(raw);
                wchar_t path[32768]{};
                DWORD n=GetModuleFileNameW(nullptr,path,32768);
#ifdef CEC_EMBEDDED_SUPPORT
                // The helper is part of this executable. Never resolve it from
                // a sibling app, the current directory, or a peer window.
                if(dock.appId==supportHost&&n&&n<32768&&
                   !_wcsicmp(fs::path(path).filename().c_str(),L"cec-support.exe")){
                    supportWorker=path;
                    base=supportWorker.parent_path();
                    installedHost=!_wcsicmp(base.c_str(),(local/L"CEC Support").c_str());
                }
#endif
                for(auto& p:products)if(p.id==dock.appId&&n&&n<32768){
                    base=local/p.prefix;
                    installedHost=!_wcsicmp(path,(base/p.exe).c_str());
                }
            }
        }
        return true;
    }
    bool ensurePanel(){
        if(panel)return true;
        panel=CreateWindowExW(0,L"STATIC",L"Applications",WS_CHILD|WS_CLIPSIBLINGS|SS_NOTIFY,
            0,0,1,1,dock.root,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!panel)return false;
        if(SetWindowSubclass(panel,proc,1,(DWORD_PTR)this))return true;
        DestroyWindow(panel);panel=nullptr;return false;
    }
    HWND live(int i)const{
        for(const auto& row:dock.rows)if(row.id==products[i].id&&dock.member(row.root))return row.root;
        return nullptr;
    }
    void refresh(bool rebuild=false){
        nextInventory=GetTickCount64()+30000;
        bool dirty=false;
        for(int i=0;i<count;i++)if(active!=i){
            const auto& p=products[i];
            auto prior=rows[i].state;
            bool hadIcon=bool(icons[i]);
            const auto state=p.id==dock.appId||live(i)?State::installed:
                dock.hiddenTest?State::available:inventory(p);
            if(state!=prior&&(state!=State::available||prior!=State::failed))rows[i]={state,{}};
            if(state!=State::installed)icons[i].reset();
            else {
                if(details==i)details=-1;
                if(!icons[i]&&p.id==dock.appId)icons[i]=dock.ownIcon;
                if(!icons[i])for(const auto& appRow:dock.rows){
                    if(appRow.id==p.id&&appRow.icon){icons[i]=appRow.icon;break;}
                }
                if(!icons[i]&&!dock.hiddenTest&&installedHost){
                    HICON icon=nullptr;
                    if(ExtractIconExW((local/p.prefix/p.exe).c_str(),0,&icon,nullptr,1)==1&&icon)
                        icons[i]=AppIcon(icon,DestroyIcon);
                }
            }
            dirty|=rows[i].state!=prior||hadIcon!=bool(icons[i]);
        }
        if(dirty||rebuild){
            if(down)endPress({},true);
            arrange();dock.repaint();
            if(open){scroll=std::min(scroll,maxScroll());InvalidateRect(panel,nullptr,FALSE);}
        }
    }
    // Give a cold launch its destination before its first layout. Existing v1
    // hosts already understand this record. No executable or arguments in it.
    Placement priorPlacement{},pendingPlacement{};
    bool havePrior=false,prepared=false;
    void preparePlacement(int i){
        auto h=anchor();
        if(!h||IsIconic(h)||dock.store.empty()||!get(h,group))return;
        for(auto peer:dock.peers(true))if(get(peer,identity)==products[i].id)return;
        auto key=std::to_wstring(products[i].id);
        havePrior=GetPrivateProfileStructW(L"Windows",key.c_str(),&priorPlacement,
            sizeof priorPlacement,dock.store.c_str())!=FALSE;
        auto& p=pendingPlacement;
        p.key=get(h,group);p.selected=products[i].id;
        p.slot=DWORD(dock.rows.size()+1);p.bounds=dock.box(h);p.maximized=IsZoomed(h)!=FALSE;
        if(p.maximized){
            WINDOWPLACEMENT place{sizeof place};
            if(GetWindowPlacement(h,&place))p.bounds=place.rcNormalPosition;
        }
        prepared=WritePrivateProfileStructW(L"Windows",key.c_str(),&p,sizeof p,dock.store.c_str())!=FALSE;
    }
    void stopOpening(bool failed=false){
        if(failed&&prepared&&opening>=0){
            // A concurrent user move or a newer launch always wins.
            auto key=std::to_wstring(products[opening].id);
            Placement current{};
            if(GetPrivateProfileStructW(L"Windows",key.c_str(),&current,sizeof current,dock.store.c_str())&&
               !memcmp(&current,&pendingPlacement,sizeof current)){
                if(havePrior)WritePrivateProfileStructW(L"Windows",key.c_str(),&priorPlacement,sizeof priorPlacement,dock.store.c_str());
                else WritePrivateProfileStringW(L"Windows",key.c_str(),nullptr,dock.store.c_str());
            }
        }
        prepared=false;
        KillTimer(panel,3);opening=-1;put(dock.root,invited,0);
    }
    HWND anchor()const{
        if(!get(dock.root,parked))return dock.root;
        for(auto h:dock.peers())if(!get(h,parked))return h;
        return nullptr;
    }
    bool switchTo(int i,bool* present=nullptr){
        HWND visible=anchor();
        if(!visible||dock.covered()||IsIconic(visible))return false;
        for(auto peer:dock.peers(true)){
            if(peer==dock.root||get(peer,identity)!=products[i].id)continue;
            if(present)*present=true;
            startups[i].clear();
            if(!IsWindowEnabled(peer))continue;
            if(!dock.same(peer)){
                if(get(peer,parked)||!get(peer,group)||
                   (!dock.hiddenTest&&(!IsWindowVisible(peer)||IsIconic(peer))))continue;
                if(dock.shared()){
                    // Keep the entire existing group and its bounds. Only the
                    // new peer can move its own window into this workspace.
                    if(opening==i&&get(dock.root,invited)!=(ULONG_PTR)peer){
                        put(dock.root,invited,(ULONG_PTR)peer);
                        if(!PostMessageW(peer,invite,(WPARAM)dock.root,(LPARAM)visible))put(dock.root,invited,0);
                    }
                    return false;
                }
                put(dock.root,group,get(peer,group));
                put(dock.root,order,get(peer,order)+1);
                put(dock.root,cec::active,std::max<ULONG_PTR>(GetTickCount64(),get(peer,cec::active)+1));
                dock.collect(false);
            }
            stopOpening();
            if(open)toggle();
            if(visible==dock.root)dock.choose(peer,false);
            return true;
        }
        return false;
    }
    void joined()override{
        if(attention>=0&&live(attention)){attention=-1;launchError.clear();}
        if(opening>=0){
            if(auto peer=live(opening)){
                stopOpening();
                if(open)toggle();
                if(!get(dock.root,parked))dock.choose(peer,false);
            }
            return;
        }
        if(!dock.tabs()&&!hasOtherProducts())toggle();
    }
    void awaitWindow(){
        if(opening<0)return;
        if(GetTickCount64()>=deadline){
            stopOpening(true);launchError=L"Could not open. Try again.";
            InvalidateRect(panel,nullptr,FALSE);
        }else switchTo(opening);
    }
    // A tray install is an explicit request to open this product. The same
    // checks and fixed executable path apply as for a click on an installed row.
    void activate(int i,bool afterSetup=false){
        if((!open&&!afterSetup)||!canSelect(i)||dock.covered()||dock.slot.id)return;
        if(i==opening)return;
        if(!afterSetup&&!dock.hiddenTest){refresh();if(!canSelect(i))return;}
        selectInstalled(i);
    }
    // A host click must not imitate an install or open the drawer. The timer
    // for a cold launch still needs its hidden child, even on the first click.
    bool openInstalled(int i){
        const auto root=dock.root;
        if(i<0||i>=count||products[i].id==dock.appId||dock.reserved(products[i].id)||
           dock.covered()||dock.slot.id||dock.handoff||dock.closeRequested||dock.restoring||
           dock.moving||dock.pressed||dock.changing||dock.resumeOwner||get(root,request)||
           get(root,parked)||get(root,dismissing)||
           get(root,tearing)||get(root,updating)>=verifying||!IsWindowEnabled(root)||IsIconic(root)||
           open||down||sorting||active>=0||pendingSetup>=0||opening>=0)return false;
        if(!dock.hiddenTest&&(!IsWindowVisible(root)||GetForegroundWindow()!=root))return false;
        // A hidden fixture supplies its own inventory for cold launches.
        if(!dock.hiddenTest||live(i))refresh();
        if(!canSelect(i)||closing(products[i].id)||!ensurePanel())return false;
        return selectInstalled(i);
    }
    // True means a navigation request was accepted. A new process may still
    // fail to join. Use the existing timeout, invitation and placement cleanup.
    bool selectInstalled(int i){
        if(opening>=0)stopOpening(true);
        attention=-1;launchError.clear();
        if(products[i].id==dock.appId){if(open)toggle();return false;}
        if(closing(products[i].id)){
            attention=i;
            launchError=L"Check "+wstring(products[i].title)+L"’s dialog.";
            InvalidateRect(panel,nullptr,FALSE);
            return false;
        }
        if(!SetTimer(panel,3,150,nullptr)){launchError=L"Could not open. Try again.";return false;}
        opening=i;deadline=GetTickCount64()+30000;
        bool present=false;
        if(switchTo(i,&present)||get(dock.root,invited))return true;
        if(present){
            // A disabled, minimized or parked peer in another group owns
            // its product already. Do not start an undockable second copy.
            stopOpening();attention=i;
            launchError=L"Check the other window.";
            InvalidateRect(panel,nullptr,FALSE);
            return false;
        }
        preparePlacement(i);
        if(!dock.hiddenTest&&!starting(i)&&!launchInstalled(i)){
            stopOpening(true);launchError=L"Could not open. Try again.";
        }
        InvalidateRect(panel,nullptr,FALSE);
        return opening==i;
    }
    bool launchInstalled(int i){
        const auto& p=products[i];
        if(dock.hiddenTest||!installedHost||!p.upgrade||closing(p.id)||starting(i))return false;
        const auto dir=local/p.prefix,exe=dir/p.exe;
        auto valid=[](const fs::path& path,bool folder){
            auto a=GetFileAttributesW(path.c_str());
            return a!=INVALID_FILE_ATTRIBUTES&&!(a&FILE_ATTRIBUTE_REPARSE_POINT)&&
                   bool(a&FILE_ATTRIBUTE_DIRECTORY)==folder;
        };
        STARTUPINFOW si{sizeof(si)};PROCESS_INFORMATION pi{};
        if(!valid(dir,true)||!valid(exe,false))return false;
        const auto claim=claimStart(i);
        if(claim!=Claim::owned)return claim==Claim::pending;
        for(auto peer:dock.peers(true))if(get(peer,identity)==p.id){
            startups[i].clear();return true;
        }
        if(closing(p.id)||!SetTimer(dock.bar,startupPoll,350,nullptr)||
           !CreateProcessW(exe.c_str(),nullptr,nullptr,nullptr,FALSE,0,nullptr,dir.c_str(),&si,&pi)){
            startups[i].clear();return false;
        }
        CloseHandle(pi.hThread);
        startups[i].process.h=pi.hProcess;
        startups[i].until=GetTickCount64()+30000;
        return true;
    }
    vector<DWORD> testReopen;
    int pendingSetup=-1;
    ULONG_PTR setupGroup=0;
    ULONGLONG launchUntil=0;
    void pendingLaunches()override{
        if(pendingSetup<0)return;
        const int i=pendingSetup;
        const bool valid=GetTickCount64()<launchUntil&&setupGroup==get(dock.root,group)&&
            !dock.removed&&!dock.restoring&&!dock.handoff&&!get(dock.root,dismissing);
        if(valid&&(dock.slot.id||dock.covered()||opening>=0||!anchor()))return;
        pendingSetup=-1;KillTimer(dock.bar,launchPoll);
        if(!valid||rows[i].state!=State::installed)return;
        if(!dock.hiddenTest&&inventory(products[i])!=State::installed)return;
        activate(i,true);
    }
    void openGroup()override{
        if(dock.restoring||dock.removed||dock.handoff||get(dock.root,parked)||
           (!dock.hiddenTest&&!installedHost)||dock.store.empty())return;
        const auto key=get(dock.root,group);
        const auto name=std::to_wstring(key);
        wchar_t members[512]{};
        auto n=GetPrivateProfileStringW(L"ClosedGroups",name.c_str(),L"",members,512,dock.store.c_str());
        if(!n||n>=511)return;
        auto included=[&](DWORD id){
            return wcsstr(members,(L","+std::to_wstring(id)+L",").c_str())!=nullptr;
        };
        if(!included(dock.appId))return;
        // Claim a single restoration. Startup callbacks from the companions
        // cannot fan out again. Only compiled, registered paths may launch.
        const auto lockName=L"Local\\CEC.Dock.Restore."+name;
        HANDLE claim=CreateMutexW(nullptr,FALSE,lockName.c_str());
        if(!claim)return;
        if(GetLastError()==ERROR_ALREADY_EXISTS){CloseHandle(claim);return;}
        if(!GetPrivateProfileStringW(L"ClosedGroups",name.c_str(),L"",members,512,dock.store.c_str())||
           !WritePrivateProfileStringW(L"ClosedGroups",name.c_str(),nullptr,dock.store.c_str())){
            CloseHandle(claim);return;
        }
        put(dock.root,reopening,GetTickCount64()+30000);
        put(dock.root,cec::active,std::max<ULONG_PTR>(3,GetTickCount64()));
        auto liveWindows=dock.peers(true);
        for(int i=0;i<count;++i){
            const auto& p=products[i];
            if(!p.upgrade||p.id==dock.appId||!included(p.id))continue;
            Placement other{};
            if(!GetPrivateProfileStructW(L"Windows",std::to_wstring(p.id).c_str(),&other,sizeof other,dock.store.c_str())||
               other.key!=key)continue;
            auto existing=std::find_if(liveWindows.begin(),liveWindows.end(),[&](HWND h){return get(h,identity)==p.id;});
            if(existing!=liveWindows.end()){
                // Reopen supersedes an earlier close still in the peer's queue.
                // A moved or detached peer belongs to its new group.
                HWND peer=*existing;
                if(dock.same(peer)&&get(peer,dismissing)==key){
                    put(peer,dismissing,0);
                    PostMessageW(peer,changed,0,0);
                }
                continue;
            }
            if(closing(p.id))continue;
            if(dock.hiddenTest)testReopen.push_back(p.id);
            else if(inventory(p)==State::installed)launchInstalled(i);
        }
        CloseHandle(claim);
    }
    void toggle()override{
        if(!ensurePanel())return;
        if(down)endPress({},true);
        open=!open;hot=down=0;keyFocus=closeId;details=-1;attention=-1;launchError.clear();
        if(!open){
            if(opening>=0)stopOpening(true);
            if(GetCapture()==panel)ReleaseCapture();
            if(!dock.hiddenTest&&GetFocus()==panel)
                SetFocus(IsChild(dock.root,previousFocus)?previousFocus:dock.root);
            ShowWindow(panel,SW_HIDE);
            dock.transition(false);
            if(active<0)KillTimer(panel,1);
            return;
        }
        scroll=0;updateFrame={};readHidden();refresh(true);requestCatalog();dock.transition(false);
        if(!dock.hiddenTest){
            SetTimer(panel,1,30000,nullptr);previousFocus=GetFocus();
            SetFocus(panel);
        }
    }
    void position()override{
        auto r=dock.body;
        const bool side=dock.shared()&&!dock.tabs();
        const int y=side?dock.px(dock.header):r.top;
        SetWindowPos(panel,side?HWND_TOP:dock.bar,0,y,r.left,r.bottom-y,
                     SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOCOPYBITS);
        InvalidateRect(panel,nullptr,FALSE);
    }
    // Only the pinned installer component may prepare
    // a package. Inherit just the private output pipe and a null input.
    bool prepare(const Product& p){
        SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
        Resource writer,input;
        if(!CreatePipe(&pipe.h,&writer.h,&sa,0)||!SetHandleInformation(pipe.h,HANDLE_FLAG_INHERIT,0))return false;
        input.h=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,nullptr);
        if(input.h==INVALID_HANDLE_VALUE)return false;
        STARTUPINFOEXW si{};si.StartupInfo.cb=sizeof(si);
        si.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
        si.StartupInfo.hStdOutput=si.StartupInfo.hStdError=writer.h;
        si.StartupInfo.hStdInput=input.h;
        SIZE_T size=0;InitializeProcThreadAttributeList(nullptr,1,0,&size);
        vector<BYTE> storage(size);
        si.lpAttributeList=(LPPROC_THREAD_ATTRIBUTE_LIST)storage.data();
        if(!InitializeProcThreadAttributeList(si.lpAttributeList,1,0,&size))return false;
        HANDLE handles[]={input.h,writer.h};
#ifdef CEC_SHARED_WORKSPACE
        auto exe=local/L"CEC Shared"/L"Node-24.18.0-x64"/L"node.exe";
        auto helper=base/L"updater.cjs";
#else
        auto exe=base/L"runtime"/L"node.exe";
        auto helper=(dock.appId==2?base:base/L"marketplace")/L"updater.cjs";
#endif
        wstring cmd=L"\""+exe.wstring()+L"\" \""+helper.wstring()+L"\" marketplace-setup "+p.key;
#ifdef CEC_EMBEDDED_SUPPORT
        if(dock.appId==supportHost){
            exe=supportWorker;
            cmd=L"\""+exe.wstring()+L"\" prepare-workspace-setup "+p.key;
        }
#endif
        PROCESS_INFORMATION pi{};
        bool ok=UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                    handles,sizeof(handles),nullptr,nullptr)&&
            CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,
                           nullptr,base.c_str(),&si.StartupInfo,&pi);
        DeleteProcThreadAttributeList(si.lpAttributeList);
        if(ok){CloseHandle(pi.hThread);process.h=pi.hProcess;}
        return ok;
    }
    void finish(State state,LPCWSTR why=L""){
        int completed=active;
        bool launch=state==State::installed&&rows[active].state==State::setup;
        if(state==State::installed){keyFocus=select+active;details=-1;}
        rows[active]={state,why};active=-1;
        process.clear();pipe.clear();package.clear();guard.clear();pending.clear();verified.clear();digest.clear();
        KillTimer(panel,2);
        if(!open)KillTimer(panel,1);
        if(launch)setHidden(completed,false);
        arrange();dock.repaint();
        InvalidateRect(panel,nullptr,FALSE);
        if(launch){
            pendingSetup=completed;
            if(!setupGroup)setupGroup=get(dock.root,group);
            launchUntil=GetTickCount64()+210000;
            SetTimer(dock.bar,launchPoll,350,nullptr);
            pendingLaunches();
        }
    }
    void install(int i){
        if(!canInstall(i)||products[i].id==dock.appId)return;
        refresh();
        if(rows[i].state!=State::available&&rows[i].state!=State::failed)return;
        setupGroup=get(dock.root,group);
        active=i;details=-1;keyFocus=closeId;
        rows[i]={State::checking,{}};
        if(dock.hiddenTest)return; // Simulate the request only, never create an installer or worker.
        const auto& p=products[i];
        auto mutexName=wstring(L"Local\\CEC.Marketplace.")+p.key;
        guard.h=CreateMutexW(nullptr,FALSE,mutexName.c_str());
        if(!guard.h||GetLastError()==ERROR_ALREADY_EXISTS)return finish(State::failed,L"Another setup is in progress");
        if(!SetTimer(panel,2,125,nullptr)||!prepare(p))finish(State::failed,L"Updater unavailable");
    }
    void event(const std::string& line){
        auto& row=rows[active];
        if(line=="downloading")row.state=State::downloading;
        else if(line=="verifying")row.state=State::verifying;
        else if(line.rfind("verified ",0)==0&&row.state==State::verifying&&verified.empty()){
            auto pos=line.find(' ',9);
            if(pos==std::string::npos||line.size()!=pos+65){row.error=L"Invalid updater reply";return;}
            digest=line.substr(pos+1);
            wstring name(line.begin()+9,line.begin()+pos),prefix=wstring(products[active].prefix)+L"-",suffix=L"-Setup-x64.exe";
            if(name.size()>prefix.size()+suffix.size()&&name.size()<64&&name.rfind(prefix,0)==0&&
               name.compare(name.size()-suffix.size(),suffix.size(),suffix)==0&&
               name.find_first_not_of(L"0123456789.",prefix.size())==name.size()-suffix.size())verified=name;
        }else row.error=line=="offline"?L"Offline. Check your connection":
            line=="changed"?L"Release changed. Try again":
            line=="source"||line=="integrity"?L"Verification failed":
            line=="limit"?L"Download limit. Try later":
            line=="empty"||line=="missing"?L"No package available":L"Updater failed";
        InvalidateRect(panel,nullptr,FALSE);
    }
    bool setup(){
        wchar_t system[MAX_PATH]{};
        UINT n=GetSystemDirectoryW(system,MAX_PATH);
        if(!n||n>=MAX_PATH)return false;
        // Keep the signed package locked until the branded setup exits.
        auto exe=local/L"CEC Workspace"/L"Packages"/verified;
        wstring cmd=L"\""+exe.wstring()+L"\"";
        STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
        if(!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,0,nullptr,system,&si,&pi))return false;
        CloseHandle(pi.hThread);process.h=pi.hProcess;return true;
    }
    void poll(){
        if(active<0||dock.hiddenTest)return;
        bool ended=WaitForSingleObject(process.h,0)==WAIT_OBJECT_0;
        DWORD bytes=0,n=0;
        char data[256];
        while(pipe.h&&PeekNamedPipe(pipe.h,nullptr,0,nullptr,&bytes,nullptr)&&bytes){
            if(!ReadFile(pipe.h,data,std::min(bytes,256UL),&n,nullptr)||!n)break;
            pending.append(data,n);
            if(pending.size()>1024)return finish(State::failed,L"Invalid updater reply");
            for(auto pos=pending.find('\n');pos!=std::string::npos;pos=pending.find('\n')){
                event(pending.substr(0,pos));pending.erase(0,pos+1);
            }
        }
        if(!ended)return;
        DWORD code=1;GetExitCodeProcess(process.h,&code);
        process.clear();pipe.clear();
        auto row=rows[active];
        if(row.state==State::setup){
            if(code==ERROR_INSTALL_USEREXIT)return finish(State::failed,L"Setup cancelled");
            if(code==3010||code==1641)return finish(State::failed,L"Restart Windows to finish setup");
            if(code==0&&inventory(products[active])==State::installed)
                return finish(State::installed);
            return finish(State::failed,L"Setup did not complete");
        }
        if(code||verified.empty()||!row.error.empty()||!pending.empty())
            return finish(State::failed,row.error.empty()?L"Updater failed":row.error.c_str());
        auto current=inventory(products[active]);
        if(current!=State::available)return finish(current);
        if(!lockPackage(package.h,local/L"CEC Workspace"/L"Packages"/verified,digest))
            return finish(State::failed,L"Verification failed");
        if(!setup())return finish(State::failed,L"Cannot open Windows Setup");
        rows[active].state=State::setup;
        InvalidateRect(panel,nullptr,FALSE);
    }
    bool hasWorker()const{
#ifdef CEC_EMBEDDED_SUPPORT
        if(dock.appId==supportHost)return !supportWorker.empty();
#endif
        return installedHost;
    }
    bool canInstall(int i)const{
        return i>=0&&i<count&&products[i].upgrade&&products[i].id!=dock.appId&&!live(i)&&
            !dock.reserved(products[i].id)&&active<0&&pendingSetup<0&&opening<0&&(hasWorker()||dock.hiddenTest)&&
            (rows[i].state==State::available||rows[i].state==State::failed);
    }
    bool canSelect(int i)const{
        return i>=0&&i<count&&rows[i].state==State::installed&&
            (products[i].id==dock.appId||live(i)||installedHost||dock.hiddenTest);
    }
    Dock::Offer buttonOffer(int id)const{
        const int i=id-update;
        if(i<0||i>=count||!canSelect(i))return {};
        return updateFrame.find(products[i].id).action;
    }
    Dock::Offer currentOffer(int id)const{
        const int i=id-update;
        if(i<0||i>=count||!canSelect(i))return {};
        dock.refreshOwners();
        return dock.captureUpdates().find(products[i].id).action;
    }
    bool enabled(int id)const{
        if(id==closeId)return true;
        if(id==allId)return updateFrame.actions.size()>=2;
        if(id==layoutId)return dock.shared()&&dock.tabs();
        if(id<first||id>=show+count)return false;
        int index=(id-first)%slots;
        if(std::find(shown.begin(),shown.end(),index)==shown.end())return false;
        if(id>=show)return hidden[index]&&rows[index].state!=State::installed;
        if(id>=update)return bool(buttonOffer(id));
        if(id>=select)return canSelect(index);
        if(id>=learn&&id<select){
            auto s=rows[id-learn].state;
            return s==State::available||s==State::failed;
        }
        return index>=count||canInstall(index);
    }
    int span()const{RECT r{};GetClientRect(panel,&r);return int(std::round(r.right/dock.scale));}
    int head()const{return dock.shared()?0:48;}
    int listTop()const{return head()+51+(enabled(allId)?Dock::batchHeight:0);}
    int topOf(int i)const{
        int y=listTop()-scroll;
        for(int j:shown){
            if(j==i)break;
            y+=54+(rows[j].state==State::installed?0:42)+(j==details?116:0)
                +(rows[j].state==State::failed?28:0);
        }
        return y;
    }
    int maxScroll()const{
        RECT r{};GetClientRect(panel,&r);
        return std::max(0,topOf(-1)+scroll+12+(dock.shared()&&dock.tabs()?42:0)+
            (opening>=0||!launchError.empty()?32:0)-int(r.bottom/dock.scale));
    }
    void scrollBy(int dy){
        int pos=std::clamp(scroll+dy,0,maxScroll());
        if(pos!=scroll){if(down)endPress({},true);scroll=pos;hot=down=0;InvalidateRect(panel,nullptr,FALSE);}
    }
    void revealFocus(){
        if(keyFocus==closeId){scrollBy(-scroll);return;}
        if(keyFocus==allId)return;
        RECT r{};GetClientRect(panel,&r);
        int i=keyFocus==layoutId?-1:(keyFocus-first)%slots;
        int y=topOf(i),bottom=y+(i<0||keyFocus>=select?48:i==details?210:85);
        scrollBy(y<listTop()-1?y-listTop()+1:std::max(0,bottom-int(r.bottom/dock.scale)));
    }
    int hit(POINT p)const{
        int x=int(p.x/dock.scale),y=int(p.y/dock.scale),w=span();
        if(x<0||x>=w||y<0)return 0;
        if(y>=head()&&y<head()+48&&x>=w-58)return closeId;
        if(enabled(allId)&&Dock::batchHit(x,y-head()-48,w))return allId;
        if(y<listTop()-2)return 0;
        if(dock.shared()&&dock.tabs()&&y>=topOf(-1)+8&&y<topOf(-1)+40&&x>=12&&x<w-12)return layoutId;
        for(int i:shown){
            int dy=y-topOf(i);
            if(dy>=6&&dy<40&&x>=w-66&&x<w-9&&enabled(show+i))return show+i;
            if(dy>=0&&dy<46&&x>=9&&x<w-9&&canSelect(i)){
                if(abs(x-(w-27))<=15&&abs(dy-23)<=15&&buttonOffer(update+i))return update+i;
                return select+i;
            }
            if(dy>=50&&dy<82){
                if(x>=15&&x<95&&enabled(first+i))return first+i;
                if(x>=102&&x<w-10&&enabled(learn+i))return learn+i;
            }
        }
        return 0;
    }
    Dock::PressMap downMap;
    void beginPress(POINT p){
        pressPoint=p;down=hit(p);heldOffer=buttonOffer(down);
        if(down>=select&&down<update)downMap=dock.pressMap();
        sorting=false;destination=-1;offsetY=0;
    }
    void trackPress(POINT p){
        if(down<select||down>=update||dock.slot.id||dock.handoff)return;
        if(!dock.matchesPress(downMap)){endPress({},true);return;}
        if(!sorting&&abs(p.y-pressPoint.y)<dock.px(7))return;
        sorting=true;destination=-1;
        int x=int(p.x/dock.scale),y=int(p.y/dock.scale);
        int firstY=topOf(down-select),lastY=firstY;
        for(int i:shown)if(canSelect(i)){
            int topY=topOf(i);
            firstY=std::min(firstY,topY);lastY=std::max(lastY,topY);
            if(x>=0&&x<span()&&y>=listTop()-2&&y>=topY-4&&y<topY+50)destination=i;
        }
        if(x>=0&&x<span()&&y>=lastY+50&&y<dock.height&&topOf(-1)==lastY+54&&
           !(dock.shared()&&dock.tabs()&&y>=topOf(-1)+8)){
            for(int i:shown)if(canSelect(i)&&topOf(i)==lastY)destination=i;
        }
        if(int part=hit(p);part&&!(part>=select&&part<update))destination=-1;
        int baseY=topOf(down-select);
        offsetY=std::clamp(int(std::lround((p.y-pressPoint.y)/dock.scale)),firstY-baseY,lastY-baseY);
        InvalidateRect(panel,nullptr,FALSE);
    }
    void endPress(POINT p,bool cancel){
        if(!cancel)trackPress(p);
        int id=down,to=destination;bool moved=sorting;
        auto map=std::move(downMap);
        auto held=heldOffer;heldOffer={};
        down=0;sorting=false;destination=-1;offsetY=0;
        if(moved)hot=0;
        if(!dock.hiddenTest&&GetCapture()==panel)ReleaseCapture();
        InvalidateRect(panel,nullptr,FALSE);
        if(!id||cancel||(id>=select&&id<update&&!dock.matchesPress(map)))return;
        if(moved){
            if(!canSelect(id-select)||!canSelect(to))return;
            vector<DWORD> ids;
            for(int i:shown)if(canSelect(i))ids.push_back(products[i].id);
            dock.moveApp(ids,products[id-select].id,products[to].id);
        }else if(hit(p)==id){
            if(id>=update&&id<show)dock.releaseOffer(held,currentOffer(id));
            else action(id);
        }
    }
    void action(int id){
        if(!enabled(id))return;
        if(id==closeId)toggle();
        else if(id==allId){
            refreshOwners();
            dock.releaseAll(updateFrame.actions,dock.captureUpdates().actions);
        }
        else if(id==layoutId){toggle();if(!dock.hiddenTest)dock.menu(true);}
        else if(id>=show){setHidden(id-show,false);keyFocus=closeId;}
        else if(id>=update){
            dock.releaseOffer(buttonOffer(id),currentOffer(id));
        }
        else if(id>=select)activate(id-select);
        else if(id>=learn){details=details==id-learn?-1:id-learn;keyFocus=id;revealFocus();InvalidateRect(panel,nullptr,FALSE);}
        else if(id-first>=count){
            if(dock.hiddenTest)return;
            auto url=L"https://www.criticalerrorcomputing.com/pages/"+metadata(id-first)->page;
            ShellExecuteW(dock.root,L"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
        }
        else install(id-first);
    }
    void paint(HDC dc);
    static LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data){
        auto& t=*reinterpret_cast<Tray*>(data);
        POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        switch(m){
        case WM_NCDESTROY:RemoveWindowSubclass(h,proc,1);t.panel=nullptr;break;
        case WM_ERASEBKGND:return 1;
        case WM_NCHITTEST:{
            ScreenToClient(h,&p);
            MapWindowPoints(h,t.dock.root,&p,1);
            if(t.dock.frameHit(p))return HTTRANSPARENT;
            return HTCLIENT;}
        case WM_TIMER:if(w==3)t.awaitWindow();else if(w==2)t.poll();
            else if(w==1&&t.open){
                t.refresh();t.requestCatalog();
                if(!t.down&&t.dock.staleUpdates(t.updateFrame))InvalidateRect(t.panel,nullptr,FALSE);
            }return 0;
        case WM_SIZE:t.scrollBy(0);break;
        case WM_MOUSEWHEEL:t.scrollBy(-GET_WHEEL_DELTA_WPARAM(w)*72/WHEEL_DELTA);return 0;
        case WM_PRINTCLIENT:t.paint((HDC)w);return 0;
        case WM_PAINT:{PAINTSTRUCT ps{};auto dc=BeginPaint(h,&ps);t.paint(dc);EndPaint(h,&ps);return 0;}
        case WM_MOUSEMOVE:{
            if(t.down)t.trackPress(p);
            int id=t.hit(p);
            if(t.hot!=id){t.hot=id;InvalidateRect(h,nullptr,FALSE);}
            TRACKMOUSEEVENT ev{sizeof(ev),TME_LEAVE,h,0};TrackMouseEvent(&ev);return 0;}
        case WM_MOUSELEAVE:t.hot=0;InvalidateRect(h,nullptr,FALSE);return 0;
        case WM_LBUTTONDOWN:
            if(t.dock.hiddenTest)return 0;
            SetFocus(h);t.beginPress(p);
            if(t.down)SetCapture(h);InvalidateRect(h,nullptr,FALSE);return 0;
        case WM_LBUTTONUP:t.endPress(p,false);return 0;
        case WM_CAPTURECHANGED:case WM_CANCELMODE:if(t.down)t.endPress({},true);return 0;
        case WM_GETDLGCODE:return DLGC_WANTALLKEYS;
        case WM_KEYDOWN:
            if(t.down){if(w==VK_ESCAPE)t.endPress({},true);return 0;}
            if(w==VK_ESCAPE)t.toggle();
            else if(w==VK_RETURN||w==VK_SPACE){if(!(l&(1L<<30)))t.action(t.keyFocus);}
            else if(w==VK_TAB||w==VK_UP||w==VK_DOWN){
                int step=w==VK_UP||(w==VK_TAB&&(GetKeyState(VK_SHIFT)&0x8000))?-1:1;
                vector<int> stops{closeId};
                if(t.enabled(allId))stops.push_back(allId);
                for(int i:t.shown)for(int k:{select,update,show,first,learn})if(t.enabled(k+i))stops.push_back(k+i);
                if(t.enabled(layoutId))stops.push_back(layoutId);
                int n=int(stops.size()),at=int(std::find(stops.begin(),stops.end(),t.keyFocus)-stops.begin());
                t.keyFocus=stops[(at+step+n)%n];t.revealFocus();
                InvalidateRect(h,nullptr,FALSE);
            }
            return 0;
        }
        return DefSubclassProc(h,m,w,l);
    }
};

inline void Tray::paint(HDC dc){
    using namespace style;
    RECT r{};GetClientRect(panel,&r);
    if(!r.right||!r.bottom)return;
    Bitmap bitmap(r.right,r.bottom,PixelFormat32bppRGB);
    Graphics g(&bitmap);g.Clear(Color(11,11,24));
    g.ScaleTransform(dock.scale,dock.scale);g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    int w=span(),h=int(r.bottom/dock.scale);
    // Query visual state only. An installed product by itself is not an offer.
    if(!down){
        updateFrame=dock.captureUpdates();
        if(!enabled(allId)&&keyFocus==allId)keyFocus=closeId;
        scroll=std::min(scroll,maxScroll());
    }
    auto label=[&](const wstring& s,int x,int y,int width,Color ink,int size=13,bool bold=false,bool center=false){
        int kind=size>=20?1:0;
        bool custom=dock.faces&&!dock.faces->names[kind].empty();
        Font font(custom?dock.faces->names[kind].c_str():L"Segoe UI",float(size),
            !custom&&bold?FontStyleBold:FontStyleRegular,UnitPixel,custom?&dock.faces->collection:nullptr);
        SolidBrush b(ink);StringFormat fmt;
        fmt.SetLineAlignment(StringAlignmentCenter);fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        if(center)fmt.SetAlignment(StringAlignmentCenter);
        g.DrawString(s.c_str(),-1,&font,RectF(float(x),float(y-16),float(width),32),&fmt,&b);
    };
    auto control=[&](int id,LPCWSTR title,int x,int y,int width,bool accent=false){
        bool hover=id==hot||(GetFocus()==panel&&keyFocus==id);
        button(g,x,y,width,32,hover,accent,down==id);
        label(title,x,y+15,width,white,13,true,true);
        if(hover)line(g,ice,float(x+8),float(y+31),float(x+width-8),float(y+31));
    };
    int offset=head();
    auto start=g.Save();
    if(offset){
        fill(g,0,0,w,offset,0,Color(21,20,40),Color(10,10,21));
        glow(g,8,0,284,98,Color(44,121,55,201));
        spectrum(g,0,offset-1,w,1,157);
        label(L"AMS",w-56,24,40,ice,13,true,true);
    }
    g.TranslateTransform(0,REAL(offset));
    wallpaper(g,w,h-offset,int(shown.size())+(details>=0?3:1));
    blendEdge(g,w,h-offset,dock.appId==1?Color(6,6,15):Color(8,8,17));
    g.Restore(start);
    label(applicationsHeading(w),12,offset+26,w-61,white,21,true);
    int mid=w-33,y=offset+24;
    if(hot==closeId||(GetFocus()==panel&&keyFocus==closeId))
        button(g,mid-16,y-14,32,28,hot==closeId,false,down==closeId);
    for(int i:{-3,3}){
        line(g,ice,float(mid+i+2),float(y-4),float(mid+i-2),float(y),1.6f);
        line(g,ice,float(mid+i+2),float(y+4),float(mid+i-2),float(y),1.6f);
    }
    if(enabled(allId))batchButton(g,dock.faces.get(),w,offset+48,int(updateFrame.actions.size()),
        hot==allId||(GetFocus()==panel&&keyFocus==allId),down==allId&&hot==allId);
    g.SetClip(Rect(0,listTop()-2,w,std::max(0,h-listTop()+2)));
    auto paintOrder=shown;
    const int picked=sorting?down-select:-1;
    if(sorting){
        auto it=std::find(paintOrder.begin(),paintOrder.end(),picked);
        if(it!=paintOrder.end())std::rotate(it,it+1,paintOrder.end());
    }
    for(int i:paintOrder){
        const bool web=i>=count;
        const auto* meta=metadata(i);
        const auto& row=rows[i];
        DWORD app=web?0:products[i].id;
        int rowTop=topOf(i);
        if(i==picked)rowTop+=offsetY;
        else if(sorting&&canSelect(i)){
            int src=topOf(picked),adjacent=src;
            for(int j:shown)if(canSelect(j)){
                int pos=topOf(j);
                if(src<rowTop&&pos<rowTop)adjacent=std::max(adjacent,pos);
                if(src>rowTop&&pos>rowTop)adjacent=std::min(adjacent,pos);
            }
            if(src<rowTop)rowTop-=std::clamp(offsetY-(adjacent-src),0,rowTop-adjacent);
            if(src>rowTop)rowTop+=std::clamp(-offsetY-(src-adjacent),0,adjacent-rowTop);
        }
        int cy=rowTop+23;
        if(rowTop>h||rowTop+245<listTop()-2)continue;
        bool own=app==dock.appId,ready=!web&&row.state==State::installed;
        bool over=!sorting&&(hot==select+i||(GetFocus()==panel&&keyFocus==select+i));
        if(i==picked){
            fill(g,9,rowTop,w-18,46,10,Color(39,67,96),Color(17,29,52),ice);
            spectrum(g,15,rowTop+43,w-30,2,230);
            if(own)fill(g,9,rowTop+10,3,26,1,pink,pink);
        }else if(own||over){
            fill(g,9,rowTop,w-18,46,10,Color(26,53,77),Color(15,34,54),Color(41,93,122));
            glow(g,15,cy,42,23,Color(65,99,75,191));
            if(own)fill(g,9,rowTop+10,3,26,1,Color(255,90,182),pink);
        }else if(ready)glow(g,36,cy,44,23,Color(43,52,174,235));
        if(ready&&icons[i]){
            HDC dest=g.GetHDC();
            int saved=SaveDC(dest);
            IntersectClipRect(dest,0,dock.px(listTop()-2),r.right,r.bottom);
            DrawIconEx(dest,dock.px(19),dock.px(cy-14),icons[i].get(),dock.px(28),dock.px(28),0,nullptr,DI_NORMAL);
            if(saved)RestoreDC(dest,saved);
            g.ReleaseHDC(dest);
        }else{
            if(web){
                fill(g,19,cy-14,28,28,6,Color(11,13,25),Color(7,8,16),edge);
                label(meta->title.substr(0,1),19,cy,28,ice,15,true,true);
            }else productMark(g,app,19,cy,ready);
        }
        const auto item=updateFrame.find(app);
        const bool waiting=ready&&item.stage!=idle&&item.stage!=staged;
        const bool offered=ready&&bool(item.action);
        const int arrowX=w-27;
        const int labelEnd=offered?arrowX-16:enabled(show+i)?w-70:w-10;
        if(enabled(show+i))control(show+i,L"Show",w-66,rowTop+7,56);
        const int normalWidth=(offered?w-10:labelEnd)-57;
        const int nameWidth=channelSpace(g,app,57,cy,labelEnd-57,dock.faces.get(),!ready,normalWidth-(labelEnd-57));
        LPCWSTR title=web||(meta&&!products[i].builtInListing)?meta->title.c_str():products[i].title;
        label(navigationTitle(title,normalWidth),57,cy,nameWidth,!ready?faint:own||over?ice:white,14);
        if(waiting){
            label(L"…",arrowX-14,cy,28,ice,16,true,true);
        }else if(offered){
            bool hover=hot==update+i||(GetFocus()==panel&&keyFocus==update+i);
            readyArrow(g,arrowX,cy,false,hover,down==update+i&&hot==update+i);
        }
        if(ready)continue;
        if(enabled(learn+i)){
            if(web)control(first+i,L"View app",15,rowTop+50,80,false);
            else if(canInstall(i))control(first+i,row.state==State::failed?L"Retry":L"Install",15,rowTop+50,80,true);
            else label(L"Unavailable",14,rowTop+66,84,faint,12);
            const bool focus=hot==learn+i||(GetFocus()==panel&&keyFocus==learn+i);
            label(details==i?L"Show less":L"Learn more",102,rowTop+65,w-112,focus?white:ice,13,false,true);
            if(focus)line(g,ice,116,float(rowTop+77),float(w-25),float(rowTop+77));
            int below=rowTop+89;
            if(row.state==State::failed){label(row.error,15,below+10,w-30,Color(255,158,190),12);below+=28;}
            if(details==i){
                bool custom=dock.faces&&!dock.faces->names[0].empty();
                Font font(custom?dock.faces->names[0].c_str():L"Segoe UI",13,FontStyleRegular,UnitPixel,
                          custom?&dock.faces->collection:nullptr);
                SolidBrush brush(soft);
                g.DrawString(meta?meta->about.c_str():products[i].about,-1,&font,RectF(16.f,REAL(below),REAL(w-32),114.f),nullptr,&brush);
            }
        }else{
            auto status=row.state==State::checking?L"Checking latest release…":
                row.state==State::downloading?L"Downloading installer…":
                row.state==State::verifying?L"Verifying installer…":
                row.state==State::setup?L"Waiting for Windows Setup…":L"Cannot check installation";
            label(status,15,rowTop+63,w-30,ice,13);
        }
    }
    if(sorting&&destination>=0&&destination!=picked)
        spectrum(g,12,topOf(destination)+(topOf(destination)>topOf(picked)?49:-3),w-24,2,255);
    int bottom=topOf(-1)+8;
    if(dock.shared()&&dock.tabs()){control(layoutId,L"Layout settings",12,bottom,w-24);bottom+=42;}
    if(opening>=0)label(L"Opening "+wstring(products[opening].title)+L"…",15,bottom+13,w-30,ice,13);
    else if(!launchError.empty())label(launchError,15,bottom+13,w-30,Color(255,158,190),13);
    if(int more=maxScroll();more>0){
        int height=h-listTop()-1,thumb=std::max(20,height*height/(height+more));
        int y0=listTop()+(height-thumb)*scroll/more;
        line(g,faint,float(w-4),float(y0),float(w-4),float(y0+thumb),2);
    }
    Graphics output(dc);output.DrawImage(&bitmap,0,0,r.right,r.bottom);
}
}
extern "C" __declspec(dllexport) BOOL WINAPI CecMarketplaceAttach(HWND root){
    auto d=attachedDock(root);
    if(!d||d->removed||GetWindowThreadProcessId(root,nullptr)!=GetCurrentThreadId())return FALSE;
    if(d->tray)return TRUE;
    bool supported=false;
    for(const auto& p:cec::market::products)if(p.id==d->appId)supported=true;
#ifdef CEC_EMBEDDED_SUPPORT
    if(d->appId==cec::market::supportHost)supported=true;
#endif
    if(supported){
        auto tray=std::make_unique<cec::market::Tray>(*d);
        if(!tray->init())return FALSE;
        tray->syncSidebar();tray->requestCatalog();
        d->tray=std::move(tray);d->frontHandle();d->tray->openGroup();return TRUE;
    }
    return FALSE;
}

// Local UI-thread calls only. Resolve a compiled product, never a catalog row,
// executable path, HWND from a peer, or arbitrary application command.
namespace cec::market {
static Tray* companionTray(HWND root,DWORD id,int& index){
    if(!root||!id||GetWindowThreadProcessId(root,nullptr)!=GetCurrentThreadId())return nullptr;
    auto d=attachedDock(root);
    if(!d||d->removed||!d->tray||d->root!=root)return nullptr;
    for(int i=0;i<count;++i)if(products[i].id==id){
        index=i;
        return static_cast<Tray*>(d->tray.get());
    }
    return nullptr;
}
}
extern "C" __declspec(dllexport) int WINAPI CecMarketplaceInGroup(HWND root,DWORD id){
    int i=-1;
    auto t=cec::market::companionTray(root,id,i);
    if(!t)return -1;
    auto peer=t->live(i);
    return peer&&t->dock.same(peer)&&cec::get(peer,cec::identity)==id?1:0;
}
extern "C" __declspec(dllexport) BOOL WINAPI CecMarketplaceOpenInstalled(HWND root,DWORD id){
    int i=-1;
    auto t=cec::market::companionTray(root,id,i);
    return t&&t->openInstalled(i);
}
