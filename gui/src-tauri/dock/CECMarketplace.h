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
struct Product { DWORD id; LPCWSTR key,prefix,title,detail,upgrade,exe,about; };
constexpr Product products[]={
#ifdef CEC_DOCK_LOCAL_PRODUCT
    // A non-MSI host can supply its own row. It is never a download target.
    CEC_DOCK_LOCAL_PRODUCT,
#endif
#include "CECProducts.inc"
};
constexpr int count=int(std::size(products));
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
    Dock::Offer heldOffer;
    POINT pressPoint{};
    bool sorting=false;
    int destination=-1,offsetY=0;
    AppIcon icons[count];
    ULONGLONG deadline=0;
    wstring launchError;
    Resource process,pipe,guard,package;
    HWND previousFocus=nullptr;
    fs::path local,base;
    std::string pending,digest;
    wstring verified;
    bool installedHost=false;
    catalog::List entries;
    vector<int> shown;
    int scroll=0;
    std::shared_ptr<catalog::Job> job;
    ULONGLONG nextFetch=0;
    bool usedCache=false;
    explicit Tray(Dock& d):dock(d){arrange();}
    const catalog::Entry* metadata(int i)const{
        if(i>=count)return &entries[i-count];
        for(const auto& e:entries)if(e.key==products[i].key)return &e;
        return nullptr;
    }
    LPCWSTR catalogTitle(DWORD id)const override{
        for(int i=0;i<count;++i)if(products[i].id==id){
            auto e=metadata(i);return e?e->title.c_str():nullptr;
        }
        return nullptr;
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
            rows[i].state==State::installed||i==active||live(i)){
            if(std::find(shown.begin(),shown.end(),i)==shown.end())shown.push_back(i);
        }
        dock.arrangeById(shown,[](int i)->DWORD{return i<count?products[i].id:0;});
    }
    void orderChanged()override{
        if(down)endPress({},true);
        arrange();hot=0;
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
            return p.id!=dock.appId&&p.id!=dock.slot.id&&
                std::none_of(dock.rows.begin(),dock.rows.end(),[&](const Row& row){return row.id==p.id;});
        });
    }
    ~Tray()override{
        // No setup handoff after app exit. Leave any already-running MSI alone.
        if(panel)DestroyWindow(panel);
    }
    bool init(){
        if(!dock.hiddenTest){
            PWSTR raw=nullptr;
            if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&raw))){
                local=raw;CoTaskMemFree(raw);
                wchar_t path[32768]{};
                DWORD n=GetModuleFileNameW(nullptr,path,32768);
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
    void refresh(){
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
        if(dirty){if(down)endPress({},true);arrange();scroll=std::min(scroll,maxScroll());InvalidateRect(panel,nullptr,FALSE);}
    }
    // Only a click on a registered product may start its fixed local executable.
    // The other host owns its normal single-instance and tray restore behavior.
    bool switchTo(int i){
        if(dock.covered()||get(dock.root,parked)||IsIconic(dock.root))return false;
        for(auto peer:dock.peers(true)){
            if(peer==dock.root||get(peer,identity)!=products[i].id)continue;
            if(!dock.same(peer)){
                if(dock.shared()||get(peer,parked)||!get(peer,group)||
                   (!dock.hiddenTest&&(!IsWindowVisible(peer)||IsIconic(peer))))continue;
                // Join via the existing layout protocol. Keep this window in
                // place until the chosen peer has painted its first frame.
                put(dock.root,group,get(peer,group));
                put(dock.root,order,get(peer,order)+1);
                put(dock.root,cec::active,std::max<ULONG_PTR>(GetTickCount64(),get(peer,cec::active)+1));
                dock.collect(false);
            }
            if(open)toggle();
            dock.choose(peer,false);
            return true;
        }
        return false;
    }
    void joined()override{
        // A previous group can restore before the launch timer fires. Honor
        // the clicked row even if the saved selection was this host.
        if(opening>=0)if(auto peer=live(opening)){
            toggle();
            if(!get(dock.root,parked))dock.choose(peer,false);
            return;
        }
        if(!dock.tabs()&&!hasOtherProducts())toggle();
    }
    void awaitWindow(){
        if(opening<0)return;
        if(!get(dock.root,parked)&&!IsIconic(dock.root)&&GetTickCount64()<deadline&&
           !switchTo(opening))return;
        KillTimer(panel,3);
        if(GetTickCount64()>=deadline)launchError=L"Could not open. Try again.";
        opening=-1;
        InvalidateRect(panel,nullptr,FALSE);
    }
    void activate(int i){
        if(opening>=0||!open||!canSelect(i)||dock.covered()||dock.slot.id)return;
        if(products[i].id==dock.appId){toggle();return;}
        if(switchTo(i))return;
        if(!installedHost||dock.hiddenTest)return;
        refresh();
        if(!canSelect(i))return;
        const auto& p=products[i];
        const auto dir=local/p.prefix,exe=dir/p.exe;
        auto valid=[](const fs::path& path,bool folder){
            auto a=GetFileAttributesW(path.c_str());
            return a!=INVALID_FILE_ATTRIBUTES&&!(a&FILE_ATTRIBUTE_REPARSE_POINT)&&
                   bool(a&FILE_ATTRIBUTE_DIRECTORY)==folder;
        };
        STARTUPINFOW si{sizeof(si)};PROCESS_INFORMATION pi{};
        launchError.clear();
        if(!valid(dir,true)||!valid(exe,false)||!SetTimer(panel,3,150,nullptr)||
           !CreateProcessW(exe.c_str(),nullptr,nullptr,nullptr,FALSE,0,nullptr,dir.c_str(),&si,&pi)){
            KillTimer(panel,3);launchError=L"Could not open. Try again.";
        }else{
            CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
            opening=i;deadline=GetTickCount64()+20000;
        }
        InvalidateRect(panel,nullptr,FALSE);
    }
    void toggle()override{
        if(!ensurePanel())return;
        if(down)endPress({},true);
        open=!open;hot=down=0;keyFocus=closeId;details=-1;launchError.clear();
        if(!open){
            KillTimer(panel,3);opening=-1;
            if(GetCapture()==panel)ReleaseCapture();
            if(!dock.hiddenTest&&GetFocus()==panel)
                SetFocus(IsChild(dock.root,previousFocus)?previousFocus:dock.root);
            ShowWindow(panel,SW_HIDE);
            dock.transition(false);
            if(active<0)KillTimer(panel,1);
            return;
        }
        scroll=0;refresh();requestCatalog();dock.transition(false);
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
        wstring cmd=L"\""+exe.wstring()+L"\" \""+helper.wstring()+L"\" marketplace "+p.key;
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
        if(state==State::installed){keyFocus=select+active;details=-1;}
        rows[active]={state,why};active=-1;
        process.clear();pipe.clear();package.clear();guard.clear();pending.clear();verified.clear();digest.clear();
        KillTimer(panel,2);
        if(!open)KillTimer(panel,1);
        InvalidateRect(panel,nullptr,FALSE);
    }
    void install(int i){
        if(i<0||i>=count||active>=0||!installedHost||dock.hiddenTest||products[i].id==dock.appId)return;
        refresh();
        if(rows[i].state!=State::available&&rows[i].state!=State::failed)return;
        active=i;details=-1;keyFocus=closeId;
        const auto& p=products[i];
        auto mutexName=wstring(L"Local\\CEC.Marketplace.")+p.key;
        guard.h=CreateMutexW(nullptr,FALSE,mutexName.c_str());
        if(!guard.h||GetLastError()==ERROR_ALREADY_EXISTS)return finish(State::failed,L"Another setup is in progress");
        rows[i]={State::checking,{}};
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
            wstring name(line.begin()+9,line.begin()+pos),prefix=wstring(products[active].prefix)+L"-",suffix=L"-win-x64.msi";
            if(name.size()>prefix.size()+suffix.size()&&name.size()<64&&name.rfind(prefix,0)==0&&
               name.compare(name.size()-suffix.size(),suffix.size(),suffix)==0&&
               name.find_first_not_of(L"0123456789.",prefix.size())==name.size()-suffix.size())verified=name;
        }else row.error=line=="offline"?L"Offline. Check your connection":
            line=="changed"?L"Release changed. Try again":
            line=="source"||line=="integrity"?L"Verification failed":
            line=="limit"?L"Download limit. Try later":
            line=="empty"||line=="missing"?L"No stable package":L"Updater failed";
        InvalidateRect(panel,nullptr,FALSE);
    }
    bool setup(){
        wchar_t system[MAX_PATH]{};
        UINT n=GetSystemDirectoryW(system,MAX_PATH);
        if(!n||n>=MAX_PATH)return false;
        auto exe=fs::path(system)/L"msiexec.exe";
        auto file=local/L"CEC Workspace"/L"Packages"/verified;
        wstring cmd=L"\""+exe.wstring()+L"\" /i \""+file.wstring()+L"\" /norestart";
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
            if((code==0||code==3010||code==1641)&&inventory(products[active])==State::installed)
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
    bool canInstall(int i)const{
        return i>=0&&i<count&&products[i].upgrade&&active<0&&(installedHost||dock.hiddenTest)&&
            (rows[i].state==State::available||rows[i].state==State::failed);
    }
    bool canSelect(int i)const{
        return i>=0&&i<count&&rows[i].state==State::installed&&opening<0&&
            (products[i].id==dock.appId||live(i)||installedHost||dock.hiddenTest);
    }
    Dock::Offer buttonOffer(int id)const{
        const int i=id-update;
        if(i<0||i>=count||!canSelect(i))return {};
        // Only compiled product IDs can identify a live update button.
        if(auto h=live(i))return dock.offerFor(h);
        for(auto h:dock.peers(true))
            if(get(h,identity)==products[i].id&&get(h,updating)==staged)return dock.offerFor(h);
        return {};
    }
    bool enabled(int id)const{
        if(id==closeId)return true;
        if(id==layoutId)return dock.shared()&&dock.tabs();
        if(id<first||id>=update+slots)return false;
        int index=(id-first)%slots;
        if(std::find(shown.begin(),shown.end(),index)==shown.end())return false;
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
    int topOf(int i)const{
        int y=head()+51-scroll;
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
        RECT r{};GetClientRect(panel,&r);
        int i=keyFocus==layoutId?-1:(keyFocus-first)%slots;
        int y=topOf(i),bottom=y+(i<0||keyFocus>=select?48:i==details?210:85);
        scrollBy(y<head()+50?y-head()-50:std::max(0,bottom-int(r.bottom/dock.scale)));
    }
    int hit(POINT p)const{
        int x=int(p.x/dock.scale),y=int(p.y/dock.scale),w=span();
        if(x<0||x>=w||y<0)return 0;
        if(y>=head()&&y<head()+48&&x>=w-58)return closeId;
        if(y<head()+49)return 0;
        if(dock.shared()&&dock.tabs()&&y>=topOf(-1)+8&&y<topOf(-1)+40&&x>=12&&x<w-12)return layoutId;
        for(int i:shown){
            int dy=y-topOf(i);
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
    void beginPress(POINT p){
        pressPoint=p;down=hit(p);heldOffer=buttonOffer(down);
        sorting=false;destination=-1;offsetY=0;
    }
    void trackPress(POINT p){
        if(down<select||down>=update||dock.slot.id||dock.handoff)return;
        if(!sorting&&abs(p.x-pressPoint.x)+abs(p.y-pressPoint.y)<dock.px(7))return;
        sorting=true;destination=-1;
        int x=int(p.x/dock.scale),y=int(p.y/dock.scale);
        int firstY=topOf(down-select),lastY=firstY;
        for(int i:shown)if(canSelect(i)){
            int topY=topOf(i);
            firstY=std::min(firstY,topY);lastY=std::max(lastY,topY);
            if(x>=0&&x<span()&&y>=head()+49&&y>=topY-4&&y<topY+50)destination=i;
        }
        int baseY=topOf(down-select);
        offsetY=std::clamp(int(std::lround((p.y-pressPoint.y)/dock.scale)),firstY-baseY,lastY-baseY);
        InvalidateRect(panel,nullptr,FALSE);
    }
    void endPress(POINT p,bool cancel){
        if(!cancel)trackPress(p);
        int id=down,to=destination;bool moved=sorting;
        auto held=heldOffer;heldOffer={};
        down=0;sorting=false;destination=-1;offsetY=0;
        if(moved)hot=0;
        if(!dock.hiddenTest&&GetCapture()==panel)ReleaseCapture();
        InvalidateRect(panel,nullptr,FALSE);
        if(!id||cancel)return;
        if(moved){
            if(!canSelect(id-select)||!canSelect(to))return;
            vector<DWORD> ids;
            for(int i:shown)if(canSelect(i))ids.push_back(products[i].id);
            dock.moveApp(ids,products[id-select].id,products[to].id);
        }else if(hit(p)==id){
            if(id>=update)dock.releaseOffer(held,buttonOffer(id));
            else action(id);
        }
    }
    void action(int id){
        if(!enabled(id))return;
        if(id==closeId)toggle();
        else if(id==layoutId){toggle();if(!dock.hiddenTest)dock.menu(true);}
        else if(id>=update){
            auto current=buttonOffer(id);
            dock.releaseOffer(current,current);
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
            else if(w==1&&t.open){t.refresh();t.requestCatalog();}return 0;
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
                for(int i:t.shown)for(int k:{select,update,first,learn})if(t.enabled(k+i))stops.push_back(k+i);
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
    const auto running=dock.peers(true);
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
    label(L"Applications",12,offset+26,w-61,white,21,true);
    int mid=w-33,y=offset+24;
    if(hot==closeId||(GetFocus()==panel&&keyFocus==closeId))
        button(g,mid-16,y-14,32,28,hot==closeId,false,down==closeId);
    for(int i:{-3,3}){
        line(g,ice,float(mid+i+2),float(y-4),float(mid+i-2),float(y),1.6f);
        line(g,ice,float(mid+i+2),float(y+4),float(mid+i-2),float(y),1.6f);
    }
    g.SetClip(Rect(0,offset+49,w,std::max(0,h-offset-49)));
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
        if(rowTop>h||rowTop+245<offset+49)continue;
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
            DrawIconEx(dest,dock.px(19),dock.px(cy-14),icons[i].get(),dock.px(28),dock.px(28),0,nullptr,DI_NORMAL);
            g.ReleaseHDC(dest);
        }else{
            Color a=ready?ice:faint,b=ready?pink:soft;
            fill(g,19,cy-14,28,28,6,Color(11,13,25),Color(7,8,16),ready?ice:edge);
            if(web){
                label(meta->title.substr(0,1),19,cy,28,ice,15,true,true);
            }else if(app==1){
                for(int j=0;j<3;++j){
                    Pen pen(j==0?b:a,1.6f);
                    g.DrawEllipse(&pen,24+(j==1?8:j==2?4:0),cy-(j==2?8:1),9,9);
                }
            }else{
                line(g,a,24,float(cy+6),31,float(cy-7),3);
                line(g,b,35,float(cy-7),42,float(cy+6),3);
                line(g,b,31,float(cy+5),41,float(cy+5),3);
            }
        }
        bool offered=ready&&std::any_of(running.begin(),running.end(),[&](HWND window){
            return get(window,identity)==app&&get(window,updating)==staged;
        });
        const int arrowX=w-27;
        const int labelEnd=offered?arrowX-16:w-10;
        label(meta?meta->title.c_str():products[i].title,57,cy,labelEnd-57,own||over?ice:ready?white:faint,14);
        if(offered){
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
                Font font(L"Segoe UI",13,FontStyleRegular,UnitPixel);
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
    if(opening>=0)label(L"Opening…",15,bottom+13,w-30,ice,13);
    else if(!launchError.empty())label(launchError,15,bottom+13,w-30,Color(255,158,190),13);
    if(int more=maxScroll();more>0){
        int height=h-offset-52,thumb=std::max(20,height*height/(height+more));
        int y0=offset+51+(height-thumb)*scroll/more;
        line(g,faint,float(w-4),float(y0),float(w-4),float(y0+thumb),2);
    }
    Graphics output(dc);output.DrawImage(&bitmap,0,0,r.right,r.bottom);
}
}
extern "C" __declspec(dllexport) BOOL WINAPI CecMarketplaceAttach(HWND root){
    auto d=attachedDock(root);
    if(!d||d->removed||GetWindowThreadProcessId(root,nullptr)!=GetCurrentThreadId())return FALSE;
    if(d->tray)return TRUE;
    for(const auto& p:cec::market::products)if(p.id==d->appId){
        auto tray=std::make_unique<cec::market::Tray>(*d);
        if(!tray->init())return FALSE;
        tray->requestCatalog();
        d->tray=std::move(tray);d->frontHandle();return TRUE;
    }
    return FALSE;
}
