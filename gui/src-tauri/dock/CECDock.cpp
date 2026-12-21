// CEC Dock v1. Each participant owns its UI, rendering and lifetime.
// Persist visual placement by stable app ID. HWNDs and drag requests are
// session-only. No app commands, document state or cross-process parenting.
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <dwmapi.h>
#pragma comment(lib,"dwmapi.lib")
#include <gdiplus.h>
#include <dwrite_3.h>
#include <wrl/client.h>
#pragma comment(lib,"dwrite.lib")
#include <algorithm>
#include <vector>
#include <string>
#include <cmath>
#include <memory>
#include <type_traits>
#include <shlobj.h>
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"comctl32.lib")
#pragma comment(lib,"gdiplus.lib")
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")

// All hosts use the Backgrounds header geometry, in physical pixels. Measure
// only the app viewport remaining after tabs or the animated rail are removed.
extern "C" __declspec(dllexport) int WINAPI CecDockHeaderHeightAtDpi(int width,int height,UINT dpi){
    return std::max(1,int(std::lround(std::min(48.f*dpi/96,58*std::min(width/1080.f,height/686.f)))));
}
extern "C" __declspec(dllexport) int WINAPI CecDockHeaderHeight(int width,int height){
    return CecDockHeaderHeightAtDpi(width,height,GetDpiForSystem());
}

namespace cec {
static ULONG_PTR fresh(){
    GUID guid{};
    ULONGLONG id=0;
    if(SUCCEEDED(CoCreateGuid(&guid)))CopyMemory(&id,guid.Data4,sizeof id);
    return id?id:((GetTickCount64()<<32)|GetCurrentProcessId());
}
using namespace Gdiplus;
using std::wstring;
using std::vector;
constexpr wchar_t mark[]=L"CEC.Workspace.1.Member",group[]=L"CEC.Workspace.1.Group",
    active[]=L"CEC.Workspace.1.Current",request[]=L"CEC.Workspace.1.Select",
    pull[]=L"CEC.Workspace.1.Detach",tearing[]=L"CEC.Workspace.1.Tearing",
    identity[]=L"CEC.Workspace.1.ID",order[]=L"CEC.Workspace.1.Order",parked[]=L"CEC.Workspace.1.Parked",
    profile[]=L"Software\\Critical Error Computing\\Workspace";
const UINT changed=RegisterWindowMessageW(L"CEC.Workspace.1.Changed");
const UINT layout=RegisterWindowMessageW(L"CEC.Workspace.1.Layout");
// Only layout metadata crosses the process boundary. The source keeps
// capture. The detached window's UI thread owns its position and rendering.
const UINT tearBegin=RegisterWindowMessageW(L"CEC.Workspace.1.TearBegin");
const UINT tearMove=RegisterWindowMessageW(L"CEC.Workspace.1.TearMove");
const UINT tearDrop=RegisterWindowMessageW(L"CEC.Workspace.1.TearDrop");
const UINT tearCancel=RegisterWindowMessageW(L"CEC.Workspace.1.TearCancel");
constexpr UINT_PTR animate=51,health=52,ownerCheck=53,dialTick=54,catalogPoll=55;
constexpr wchar_t updating[]=L"CEC.Workspace.1.Updating",holding[]=L"CEC.Workspace.1.Holding",
    highlighted[]=L"CEC.Workspace.1.Highlighted",detached[]=L"CEC.Workspace.1.DetachedAbove";
const UINT reserveSlot=RegisterWindowMessageW(L"CEC.Workspace.1.Reserve");
const UINT offerClick=RegisterWindowMessageW(L"CEC.Workspace.1.OfferClick");
const UINT confirmClick=RegisterWindowMessageW(L"CEC.Workspace.1.ConfirmClick");
constexpr wchar_t offerKey[]=L"CEC.Workspace.1.OfferButton";
using OfferHandler=void (WINAPI *)(HWND);
enum UpdateStage:UINT {idle,downloading,staged,verifying,restarting};
constexpr int handle=1,left=2,top=3,fold=4,settings=5,pop=6,divider=7,entry=100;
constexpr int railWidth=40,defaultWidth=218,maxWidth=320;
static ULONG_PTR get(HWND h,LPCWSTR key){return (ULONG_PTR)GetPropW(h,key);}
static void put(HWND h,LPCWSTR key,ULONG_PTR n){
    if(n)SetPropW(h,key,(HANDLE)n);else RemovePropW(h,key);
}
static DWORD preferences(){
    DWORD v=0,n=sizeof v;
    RegGetValueW(HKEY_CURRENT_USER,profile,L"Navigation",RRF_RT_REG_DWORD,nullptr,&v,&n);
    return v&3;
}
// Publish one stable native icon for the lifetime of this app window.
// Every peer takes its own copy before drawing, including across restarts.
constexpr wchar_t brand[]=L"CEC.Workspace.1.AppIcon";
using AppIcon=std::shared_ptr<std::remove_pointer_t<HICON>>;
static AppIcon duplicateIcon(HICON original){
    if(original)if(auto copy=CopyIcon(original))return AppIcon(copy,DestroyIcon);
    return {};
}
static AppIcon readIcon(HWND window){
    if(auto copy=duplicateIcon((HICON)get(window,brand)))return copy;
    // Older participants only expose an icon through their window or class.
    DWORD_PTR icon=0;
    if(!SendMessageTimeoutW(window,WM_GETICON,ICON_BIG,0,SMTO_ABORTIFHUNG|SMTO_BLOCK,60,&icon))return {};
    if(!icon)icon=GetClassLongPtrW(window,GCLP_HICON);
    return duplicateIcon((HICON)icon);
}
struct Row { HWND root; wstring label; AppIcon icon; DWORD pid=0,id=0; };
// Reuse each app's own WOFF2s without installing fonts. Partners without
// the CEC font bundle use the Windows UI fonts at the same logical size.
struct Faces {
    vector<BYTE> data[3];
    PrivateFontCollection collection;
    bool available[3]{};
    wstring names[3];
    explicit Faces(DWORD app){
        using Microsoft::WRL::ComPtr;
        ComPtr<IDWriteFactory5> factory;
        if(FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory5),
            reinterpret_cast<IUnknown**>(factory.GetAddressOf()))))return;
        const wchar_t* files[]={L"saira-500",L"saira-condensed-700",L"ibm-plex-mono-500"};
        wchar_t exe[32768]{};
        if(!GetModuleFileNameW(nullptr,exe,32768))return;
        wstring dir(exe);dir.resize(dir.find_last_of(L'\\')+1);
        for(int i=0;i<3;i++){
            vector<BYTE> raw;
            if(app==2){
                auto r=FindResourceW(nullptr,MAKEINTRESOURCEW(201+i),RT_RCDATA);
                if(!r)continue;
                auto bytes=static_cast<const BYTE*>(LockResource(LoadResource(nullptr,r)));
                if(!bytes)continue;
                raw.assign(bytes,bytes+SizeofResource(nullptr,r));
            }else{
                HANDLE f=CreateFileW((dir+L"assets\\font-"+files[i]+L".woff2").c_str(),GENERIC_READ,
                                    FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
                if(f==INVALID_HANDLE_VALUE)continue;
                DWORD n=GetFileSize(f,nullptr),read=0;
                if(n&&n<1024*1024){raw.resize(n);ReadFile(f,raw.data(),n,&read,nullptr);}
                CloseHandle(f);
                if(!n||read!=n)continue;
            }
            ComPtr<IDWriteFontFileStream> stream;
            if(FAILED(factory->UnpackFontFile(DWRITE_CONTAINER_TYPE_WOFF2,raw.data(),UINT32(raw.size()),&stream)))continue;
            UINT64 n=0;void* context=nullptr;const void* bytes=nullptr;
            if(FAILED(stream->GetFileSize(&n))||!n||n>4194304||
               FAILED(stream->ReadFileFragment(&bytes,0,n,&context)))continue;
            auto p=static_cast<const BYTE*>(bytes);
            data[i].assign(p,p+n);stream->ReleaseFileFragment(context);
            available[i]=collection.AddMemoryFont(data[i].data(),INT(n))==Ok;
        }
        // The GDI+ family names of WOFF2 variable instances differ from
        // their CSS aliases. Resolve the installed faces from our own bundle.
        FontFamily families[32];int count=0;
        collection.GetFamilies(32,families,&count);
        for(int i=0;i<count;i++){
            wchar_t label[LF_FACESIZE]{};
            families[i].GetFamilyName(label);
            wstring name=label;
            if(name.find(L"Condensed")!=wstring::npos)names[1]=name;
            else if(name.find(L"Mono")!=wstring::npos)names[2]=name;
            else if(name.find(L"Medium")!=wstring::npos||name==L"Saira")names[0]=name;
        }
    }
};
struct Placement {
    ULONGLONG key=0;
    DWORD slot=0,selected=0;
    RECT bounds{};
    DWORD maximized=0;
};
static wstring layoutPath(bool test,UINT_PTR domain){
    if(test){
        wchar_t dir[MAX_PATH]{};
        GetCurrentDirectoryW(MAX_PATH,dir);
        return wstring(dir)+L"\\dock-"+std::to_wstring(domain)+L".ini";
    }
    PWSTR dir=nullptr;
    if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&dir)))return {};
    wstring path=wstring(dir)+L"\\CEC Workspace";
    CoTaskMemFree(dir);
    CreateDirectoryW(path.c_str(),nullptr);
    return path+L"\\layout-v1.ini";
}
// Optional local UI. No peer message can select a product or request setup.
struct LocalTray {
    HWND panel=nullptr;
    bool open=false;
    virtual void toggle()=0;
    virtual void position()=0;
    virtual void joined()=0;
    virtual void orderChanged()=0;
    virtual void requestCatalog()=0;
    virtual void receiveCatalog()=0;
    virtual bool hasOtherProducts()const=0;
    virtual LPCWSTR catalogTitle(DWORD id)const=0;
    virtual ~LocalTray()=default;
};
struct Dock {
    std::unique_ptr<LocalTray> tray;
    HWND root=nullptr,bar=nullptr;
    ULONG_PTR token=0;
    DWORD mode=0;
    DWORD appId=0;
    wstring store;
    bool restoring=false;
    // Only a public name, owned icon copy and layout survive a peer restart.
    struct Slot {
        DWORD id=0;
        ULONG_PTR key=0;
        size_t index=0;
        wstring label;
        AppIcon icon;
        ULONGLONG until=0;
    } slot;
    HWND cover=nullptr,resumeOwner=nullptr;
    bool handoff=false;
    // A button identifies one live offer. Never send updater arguments, a
    // function pointer, or an install command to another application.
    struct Offer {
        HWND window=nullptr;
        ULONG_PTR key=0;
        explicit operator bool()const{return window&&key;}
        bool matches(Offer b)const{return key&&window==b.window&&key==b.key;}
    };
    OfferHandler onOffer=nullptr;
    Offer heldOffer,pendingClick;
    ULONGLONG clickUntil=0;
    Offer offerFor(HWND h)const{
        if(!member(h)||get(h,updating)!=staged||slot.id||handoff)return {};
        return {h,get(h,offerKey)};
    }
    void releaseOffer(Offer held,Offer current){
        if(!held.matches(current)||!held.matches(offerFor(held.window))||get(root,parked))return;
        if(!hiddenTest&&GetForegroundWindow()!=root)return;
        pendingClick=held;clickUntil=GetTickCount64()+1500;
        if(!PostMessageW(held.window,offerClick,(WPARAM)root,(LPARAM)held.key))pendingClick={};
    }
    bool consumeClick(Offer offer){
        if(!pendingClick.matches(offer))return false;
        pendingClick={};
        return GetTickCount64()<=clickUntil&&!get(root,parked)&&offer.matches(offerFor(offer.window));
    }
    void receiveClick(HWND sender,ULONG_PTR key){
        Offer mine{root,key};
        if(!onOffer||removed||!ready||!member(sender)||!mine.matches(offerFor(root)))return;
        if(!hiddenTest&&GetForegroundWindow()!=sender)return;
        // A posted message alone cannot fire a button. The visible dock
        // must still own an unconsumed release for this exact window/offer.
        if(sender==root){
            if(!consumeClick(mine))return;
        }else{
            DWORD_PTR ok=0;
            if(!SendMessageTimeoutW(sender,confirmClick,(WPARAM)root,(LPARAM)key,
                    SMTO_BLOCK|SMTO_ABORTIFHUNG,200,&ok)||ok!=1)return;
        }
        onOffer(root);
    }
    bool showingSlot()const{return slot.id&&get(root,highlighted)==slot.id;}
    bool placeholder(const Row& r)const{return slot.id&&(!r.root||get(r.root,identity)==slot.id);}
    UINT phase(const Row& r)const{return placeholder(r)?UINT(restarting):UINT(get(r.root,updating));}
    bool covered()const{return showingSlot()||(!slot.id&&shared()&&get(root,updating)>=verifying);}
    static LRESULT CALLBACK coverProc(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
    void updateSurface();
    void refreshDial();
    void paintCover(HDC);
    void releaseSlot(){
        slot={};
        put(root,holding,0);put(root,highlighted,0);
    }
    void reserve(HWND sender);
    void updateStage(UINT stage);
    bool prepareResume();
    void resumeReady();
    Placement saved{};
    // Keep personal ordering independent of window lifetimes and the site
    // catalog. Only stable app IDs participate. Unknown rows keep their slots.
    vector<DWORD> preferred;
    void readOrder(){
        preferred.clear();
        if(store.empty())return;
        wchar_t value[2048]{};
        DWORD length=GetPrivateProfileStringW(L"Navigation",L"AppOrder",L"",value,2048,store.c_str());
        if(length>=2047)return;
        vector<DWORD> ids;
        for(auto p=value;*p;){
            wchar_t* end=nullptr;
            if(*p<L'0'||*p>L'9')return;
            DWORD id=wcstoul(p,&end,10);
            if(!id||(*end&&*end!=L',')||std::find(ids.begin(),ids.end(),id)!=ids.end())return;
            ids.push_back(id);
            p=*end?end+1:end;
        }
        preferred.swap(ids);
    }
    template<class T,class Id> void arrangeById(vector<T>& list,Id id)const{
        if(preferred.empty())return;
        auto rank=[&](const T& item){return std::find(preferred.begin(),preferred.end(),id(item));};
        vector<T> placed;
        for(auto& item:list)if(rank(item)!=preferred.end())placed.push_back(item);
        std::stable_sort(placed.begin(),placed.end(),[&](const T& a,const T& b){return rank(a)<rank(b);});
        auto it=placed.begin();
        for(auto& item:list)if(rank(item)!=preferred.end())item=std::move(*it++);
    }
    void arrangeRows(){
        if(preferred.empty()||!shared()||slot.id)return;
        arrangeById(rows,[](const Row& r){return r.id;});
        for(size_t i=0;i<rows.size();++i)if(rows[i].root==root)put(root,order,i+1);
    }
    void refreshOrder(){
        readOrder();arrangeRows();
        if(tray)tray->orderChanged();
        repaint();
    }
    bool moveApp(vector<DWORD> ids,DWORD source,DWORD targetId){
        if(!source||!targetId||source==targetId||slot.id||handoff||removed||get(root,parked))return false;
        auto src=std::find(ids.begin(),ids.end(),source),dst=std::find(ids.begin(),ids.end(),targetId);
        if(src==ids.end()||dst==ids.end())return false;
        if(src<dst)std::rotate(src,src+1,dst+1);
        else std::rotate(dst,src,src+1);
        auto merged=preferred;
        for(auto id:ids)if(std::find(merged.begin(),merged.end(),id)==merged.end())merged.push_back(id);
        size_t n=0;
        for(auto& id:merged)if(std::find(ids.begin(),ids.end(),id)!=ids.end())id=ids[n++];
        wstring value;
        for(auto id:merged){if(!value.empty())value+=L',';value+=std::to_wstring(id);}
        if(store.empty()||value.size()>=2047||
           !WritePrivateProfileStringW(L"Navigation",L"AppOrder",value.c_str(),store.c_str()))return false;
        refreshOrder();remember();
        for(auto h:peers(true))if(h!=root)PostMessageW(h,changed,4,0);
        return true;
    }
    bool readPlacement(){
        Placement p{};
        if(store.empty()||!GetPrivateProfileStructW(L"Windows",std::to_wstring(appId).c_str(),&p,sizeof p,store.c_str())
            ||!p.key||!p.selected||p.maximized>1||p.slot>1000)return false;
        auto r=p.bounds;
        if(r.left < -500000||r.top < -500000||r.right>500000||r.bottom>500000||
           r.right<=r.left||r.bottom<=r.top)return false;
        saved=p;return true;
    }
    void remember(){
        if(!ready||removed||changing||restoring||handoff||pendingOwner||floating.source||store.empty()||get(root,parked)||IsIconic(root))return;
        auto windows=peers();
        if(windows.empty())return;
        Placement p{};
        p.key=get(root,group);
        p.selected=appId;
        p.bounds=box(root);
        p.maximized=IsZoomed(root)!=FALSE;
        if(p.maximized){
            WINDOWPLACEMENT place{sizeof place};
            if(GetWindowPlacement(root,&place))p.bounds=place.rcNormalPosition;
        }
        // Keep an absent app's selected slot until it rejoins after an update.
        if(windows.size()==1&&saved.key==p.key&&!slot.id)p.selected=saved.selected;
        if(slot.id)p.selected=showingSlot()?slot.id:appId;
        for(auto h:windows){
            DWORD id=DWORD(get(h,identity));
            if(!id)continue;
            p.slot=DWORD(get(h,order));
            if(!preferred.empty()&&shared()&&!slot.id)
                for(size_t i=0;i<rows.size();++i)if(rows[i].root==h)p.slot=DWORD(i+1);
            if(h==root)saved=p;
            WritePrivateProfileStructW(L"Windows",std::to_wstring(id).c_str(),&p,sizeof p,store.c_str());
        }
    }
    void restore(){
        if(resumeOwner||!restoring||removed||(!hiddenTest&&!IsWindowVisible(root)))return;
        bool found=readPlacement();
        if(found){
            put(root,group,(ULONG_PTR)saved.key);put(root,order,saved.slot);
            put(root,active,saved.selected==appId?2:1);
        }
        put(root,mark,domain);
        if(found){
            auto r=saved.bounds;
            MONITORINFO mi{sizeof mi};
            GetMonitorInfoW(MonitorFromRect(&r,MONITOR_DEFAULTTONEAREST),&mi);
            auto work=mi.rcWork;
            LONG w=std::min(work.right-work.left,std::max(820L,r.right-r.left));
            LONG h=std::min(work.bottom-work.top,std::max(560L,r.bottom-r.top));
            LONG x=std::clamp(r.left,work.left,work.right-w);
            LONG y=std::clamp(r.top,work.top,work.bottom-h);
            if(!hiddenTest)reveal({x,y,x+w,y+h},saved.maximized!=0);
        }
        restoring=false;
        reconcile();notify();
    }
    bool hiddenTest=false,changing=false,removed=false,moving=false,ready=false;
    UINT_PTR domain=1;
    float scale=1,handleScale=1;
    HWND hints[2]{};
    RECT shown{},beforeMove{};
    int zone=0;
    bool caption=false,handleClick=false,gripClick=false;
    int header=48;
    HWND pendingOwner=nullptr;
    ULONGLONG pendingSince=0;
    struct Floating {
        HWND source=nullptr;
        ULONG_PTR key=0,slot=0,selection=0;
        RECT home{};
        bool maximized=false,returnReady=false;
        POINT offset{},pointer{};
    } floating;
    void frontHandle(){
        // WebView2 can insert a child after attachment. Only reorder siblings.
        if(marketOpen()&&shared()&&!tabs()){
            if(GetWindow(root,GW_CHILD)!=tray->panel)
                SetWindowPos(tray->panel,HWND_TOP,0,0,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOMOVE);
            if(GetWindow(tray->panel,GW_HWNDNEXT)!=bar)
                SetWindowPos(bar,tray->panel,0,0,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOMOVE);
            return;
        }
        if(bar&&GetWindow(root,GW_CHILD)!=bar)
            SetWindowPos(bar,HWND_TOP,0,0,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOMOVE);
        if(tray&&tray->open&&GetWindow(bar,GW_HWNDNEXT)!=tray->panel)
            SetWindowPos(tray->panel,bar,0,0,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOMOVE);
    }
    int width=0,height=0,inset=0,from=0,to=0,pressed=0,hot=0;
    int expanded=defaultWidth,dragWidth=0;
    ULONGLONG started=0;
    HWND candidate=nullptr,dragged=nullptr;
    POINT start{};
    AppIcon ownIcon;
    vector<Row> rows;
    std::unique_ptr<Faces> faces;
    RECT body{};
    bool shared() const{return rows.size()>1;}
    // Two independent top-level windows overlap during handoff. Keep both
    // on one flat frame policy for the entire group, including parked tabs.
    // Standalone CEC windows use the normal Windows style and transitions.
    bool groupedFrame=false,ownsOutline=false,shaping=false,cornerChanged=false;
    int cornerPreference=0,outlineWidth=0,outlineHeight=0,outlineDiameter=0;
    // On Windows 11 an explicitly rounded, borderless HWND can still cast a
    // shadow with non-client rendering disabled. During a tab switch both
    // HWNDs are briefly visible. Give them the same explicit silhouette for
    // the lifetime of the group, including while parked behind the other app.
    void fitOutline(){
        if(!ownsOutline||shaping||removed||IsIconic(root))return;
        RECT r{};if(!GetWindowRect(root,&r))return;
        int w=r.right-r.left,h=r.bottom-r.top;
        if(w<1||h<1)return;
        int d=IsZoomed(root)?0:std::min({w,h,MulDiv(16,GetDpiForWindow(root),96)});
        if(w==outlineWidth&&h==outlineHeight&&d==outlineDiameter)return;
        HRGN shape=d?CreateRoundRectRgn(0,0,w+1,h+1,d,d):CreateRectRgn(0,0,w,h);
        if(!shape)return;
        // SetWindowRgn synchronously sends window position messages.
        shaping=true;
        if(SetWindowRgn(root,shape,IsWindowVisible(root))){
            outlineWidth=w;outlineHeight=h;outlineDiameter=d;
        }else DeleteObject(shape);
        shaping=false;
    }
    void setGroupedFrame(bool enabled){
        if(enabled==groupedFrame)return;
        groupedFrame=enabled;
        BOOL suppress=enabled?TRUE:FALSE;
        DWMNCRENDERINGPOLICY policy=enabled?DWMNCRP_DISABLED:DWMNCRP_USEWINDOWSTYLE;
        if(enabled)DwmSetWindowAttribute(root,DWMWA_TRANSITIONS_FORCEDISABLED,&suppress,sizeof suppress);
        DwmSetWindowAttribute(root,DWMWA_NCRENDERING_POLICY,&policy,sizeof policy);
        if(enabled){
            // Never replace a host-owned shape (including older Windows
            // fallback regions). Remember the host's actual corner setting.
            HRGN existing=CreateRectRgn(0,0,0,0);
            ownsOutline=existing&&GetWindowRgn(root,existing)==ERROR;
            if(existing)DeleteObject(existing);
            if(ownsOutline){
                int square=DWMWCP_DONOTROUND;
                cornerChanged=SUCCEEDED(DwmGetWindowAttribute(root,DWMWA_WINDOW_CORNER_PREFERENCE,
                                         &cornerPreference,sizeof cornerPreference))&&
                    SUCCEEDED(DwmSetWindowAttribute(root,DWMWA_WINDOW_CORNER_PREFERENCE,&square,sizeof square));
                fitOutline();
            }
        }else{
            if(cornerChanged)DwmSetWindowAttribute(root,DWMWA_WINDOW_CORNER_PREFERENCE,
                                                   &cornerPreference,sizeof cornerPreference);
            cornerChanged=false;
            bool clear=ownsOutline&&outlineWidth;
            ownsOutline=false;
            outlineWidth=outlineHeight=outlineDiameter=0;
            if(clear)SetWindowRgn(root,nullptr,IsWindowVisible(root));
        }
        if(!enabled)DwmSetWindowAttribute(root,DWMWA_TRANSITIONS_FORCEDISABLED,&suppress,sizeof suppress);
    }
    bool marketOpen() const{return tray&&tray->open;}
    int railPixels()const{return shared()&&!tabs()?px(inset):0;}
    bool tabs() const{return (mode&1)!=0;}
    bool compact() const{return (mode&2)!=0;}
    bool member(HWND h) const{return h&&get(h,mark)==domain;}
    bool same(HWND h) const{return member(h)&&get(root,group)&&get(h,group)==get(root,group);}
    int px(int n) const{return int(std::lround(n*scale));}
    static BOOL CALLBACK enumerate(HWND h,LPARAM arg){
        auto out=reinterpret_cast<vector<HWND>*>(arg);
        if(GetPropW(h,mark))out->push_back(h);
        return TRUE;
    }
    vector<HWND> peers(bool all=false) const{
        vector<HWND> found;
        EnumWindows(enumerate,(LPARAM)&found);
        found.erase(std::remove_if(found.begin(),found.end(),[&](HWND h){
            return !member(h)||(!all&&h!=root&&!same(h));
        }),found.end());
        if(resumeOwner&&!member(root))found.push_back(root);
        std::sort(found.begin(),found.end(),[](HWND a,HWND b){
            auto x=get(a,order),y=get(b,order);
            return x==y?(UINT_PTR)a<(UINT_PTR)b:x<y;
        });
        return found;
    }
    void notify(bool all=false){
        for(auto h:peers(all))if(h!=root)PostMessageW(h,changed,0,0);
    }
    void repaint(){
        InvalidateRect(bar,nullptr,FALSE);
    }
    void size(){
        if(IsIconic(root)||!ready)return;
        fitOutline();
        RECT r{};GetClientRect(root,&r);
        if(r.right<1||r.bottom<1)return;
        scale=std::max(.5f,std::min({GetDpiForWindow(root)/96.f,r.right/800.f,r.bottom/510.f}));
        width=int(r.right/scale);height=int(r.bottom/scale);
        // A restored workspace must always have a usable switcher, including
        // before WM_TIMER can run on a busy video player's UI thread.
        if(shared()&&!tabs()&&inset<railWidth){
            KillTimer(bar,animate);started=0;
            inset=to=compact()||marketOpen()?railWidth:expanded;
        }
        // Only one left drawer. When docked on the left, the live rows
        // already are the application list. Top tabs retain their own strip.
        int y=shared()&&tabs()?px(48):0,x=marketOpen()?px(std::max(defaultWidth,expanded)):railPixels();
        float dpiScale=GetDpiForWindow(root)/96.f;
        const int appHeader=CecDockHeaderHeightAtDpi(r.right-x,r.bottom-y,GetDpiForWindow(root));
        handleScale=shared()?scale:std::min(appHeader/48.f,dpiScale);
        int barWidth=shared()?(tabs()?r.right:railPixels()):int(std::ceil(58*handleScale));
        // The header and the app list live in the SAME opaque child. Its
        // bounds cover exactly the part excluded from the content viewport.
        int barHeight=shared()?(tabs()?px(48):r.bottom):int(std::ceil(40*handleScale));
        header=railPixels()?int(std::lround(appHeader/scale)):48;
        float mid=appHeader*.5f;
        int pad=shared()?0:int(std::round(mid-20*handleScale));
        // Keep the resize border outside the handle. The header owns this space.
        int gutter=shared()?0:int(std::round(8*handleScale));
        SetWindowPos(bar,nullptr,gutter,pad,barWidth,barHeight,
            SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOCOPYBITS|SWP_SHOWWINDOW);
        frontHandle();
        RECT next{x,y,r.right,r.bottom};
        if(!EqualRect(&body,&next)){
            body=next;
            PostMessageW(root,layout,0,0);
        }
        updateSurface();
        if(tray&&tray->open)tray->position();
        repaint();
    }
    bool animateSidebar(int target,bool smooth)const{
        return smooth&&inset>=railWidth&&target>=railWidth;
    }
    void transition(bool smooth){
        int target=shared()&&!tabs()?(marketOpen()?std::max(defaultWidth,expanded):compact()?railWidth:expanded):0;
        // Only interpolate between two already usable sidebar widths.
        // First join, restore, rejoin and tabs -> sidebar are synchronous.
        smooth=animateSidebar(target,smooth);
        if(smooth&&target==to&&started){size();return;}
        BOOL effects=TRUE;
        SystemParametersInfoW(SPI_GETMENUANIMATION,0,&effects,0);
        to=target;from=inset;
        KillTimer(bar,animate);
        started=0;
        if(shared()&&!tabs()&&smooth&&effects&&from!=to&&!hiddenTest&&IsWindowVisible(root)&&SetTimer(bar,animate,15,nullptr))
            started=GetTickCount64();
        else inset=to;
        size();
    }
    void advance(){
        if(!started)return;
        double a=std::max(0.,1.-(GetTickCount64()-started)/180.);
        inset=to+int(std::lround((from-to)*a*a*a));
        if(inset==to){KillTimer(bar,animate);started=0;}
        size();
    }
    void loadIcon(Row& row){
        if(!row.root||row.icon)return;
        if(row.root==root){
            if(!ownIcon){
                ownIcon=readIcon(root);
                if(ownIcon)put(root,brand,(ULONG_PTR)ownIcon.get());
            }
            row.icon=ownIcon;
        }else row.icon=readIcon(row.root);
    }
    void collect(bool smooth=true){
        vector<Row> next;
        for(HWND h:peers()){
            wchar_t name[100]{};GetWindowTextW(h,name,100);
            DWORD pid=0;GetWindowThreadProcessId(h,&pid);
            Row row{h,name,{},pid,DWORD(get(h,identity))};
            for(const auto& prior:rows)if(prior.root==h&&prior.pid==pid&&prior.id==row.id){
                row.icon=prior.icon;break;
            }
            loadIcon(row);
            next.push_back(std::move(row));
        }
        rows.swap(next);
        arrangeRows();
        if(slot.id){
            if(slot.key!=get(root,group))releaseSlot();
            else if(std::none_of(rows.begin(),rows.end(),[&](const Row& r){return placeholder(r);}))
                rows.insert(rows.begin()+std::min(slot.index,rows.size()),{nullptr,slot.label,slot.icon});
        }
        setGroupedFrame(shared());
        if(pressed==divider)finish(true);
        DWORD savedWidth=defaultWidth;
        if(!hiddenTest){
            mode=preferences();
            DWORD bytes=sizeof savedWidth;
            if(RegGetValueW(HKEY_CURRENT_USER,profile,L"SidebarWidth",RRF_RT_REG_DWORD,nullptr,&savedWidth,&bytes)!=ERROR_SUCCESS)
                savedWidth=defaultWidth;
        }else{
            mode=GetPrivateProfileIntW(L"Fixture",L"Navigation",0,store.c_str())&3;
            savedWidth=GetPrivateProfileIntW(L"Fixture",L"SidebarWidth",defaultWidth,store.c_str());
        }
        expanded=savedWidth>railWidth&&savedWidth<=maxWidth?int(savedWidth):defaultWidth;
        if(shared()&&marketOpen())tray->joined();
        if(shared()){
            if(tray)tray->requestCatalog();
            SetTimer(bar,health,900,nullptr);
        }
        else KillTimer(bar,health);
        transition(smooth);refreshDial();
    }
    static RECT box(HWND h){RECT r{};GetWindowRect(h,&r);return r;}
    void reveal(RECT r,bool maximized=false,HWND prior=nullptr){
        changing=true;
        if(!hiddenTest){
            // A maximized peer already at the destination must never show
            // its normal rectangle between the two maximized frames.
            RECT current=box(root);
            const bool aligned=prior&&!IsIconic(root)&&EqualRect(&r,&current)&&
                (IsZoomed(root)!=FALSE)==maximized;
            if(!aligned&&(IsZoomed(root)||IsIconic(root)))ShowWindow(root,SW_SHOWNOACTIVATE);
            // Take the outgoing app's place in the stacking order. A hidden
            // peer may otherwise reappear behind an unrelated foreground app.
            UINT flags=SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOOWNERZORDER;
            if(aligned)flags|=SWP_NOMOVE|SWP_NOSIZE;
            if(!prior||!IsWindowVisible(prior))flags|=SWP_NOZORDER;
            if(!SetWindowPos(root,prior,r.left,r.top,r.right-r.left,r.bottom-r.top,flags))
                SetWindowPos(root,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,flags|SWP_NOZORDER);
            if(maximized&&!aligned){
                WINDOWPLACEMENT w{sizeof w};GetWindowPlacement(root,&w);
                w.showCmd=SW_SHOWMAXIMIZED;SetWindowPlacement(root,&w);
            }
        }else if(prior){
            SetWindowPos(root,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,
                         SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER);
        }
        put(root,parked,0);
        changing=false;
    }
    void park(){
        if(get(root,parked))return;
        setGroupedFrame(true);
        put(root,parked,1);
        KillTimer(bar,dialTick);
        changing=true;
        if(!hiddenTest)ShowWindow(root,SW_HIDE);
        changing=false;
    }
    void clearGroup(){
        releaseSlot();
        pendingOwner=nullptr;
        for(auto k:{group,active,request,pull,parked,order,detached})put(root,k,0);
    }
    void leave(bool restore=false,POINT p={}){
        auto old=peers();
        bool wasParked=get(root,parked)!=0;
        clearGroup();
        put(root,group,fresh());
        if(restore){
            RECT r=box(root);
            MONITORINFO mi{sizeof mi};
            GetMonitorInfoW(MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST),&mi);
            auto work=mi.rcWork;
            LONG w=std::min({r.right-r.left,work.right-work.left,LONG(px(1180))});
            LONG h=std::min({r.bottom-r.top,work.bottom-work.top,LONG(px(810))});
            LONG x=std::clamp(p.x-65,work.left,work.right-w);
            LONG y=std::clamp(p.y-20,work.top,work.bottom-h);
            reveal({x,y,x+w,y+h});
        }else if(wasParked)reveal(box(root));
        collect();remember();
        for(HWND h:old)if(h!=root&&member(h))PostMessageW(h,changed,0,0);
    }
    void take(HWND prior){
        RECT r=box(prior);
        pendingOwner=nullptr;
        bool switching=get(root,parked)!=0;
        if(switching)collect(false);
        else setGroupedFrame(true);
        put(root,request,0);put(root,pull,0);
        reveal(r,IsZoomed(prior)!=FALSE,switching?prior:nullptr);
        if(!hiddenTest&&!IsWindowVisible(root)){put(root,parked,1);return;}
        if(switching){size();refreshDial();}else collect(false);
        // Commit the viewport and paint it before the old member may hide.
        // Even a same-size switch needs this after its render surface was lost.
        SendMessageW(root,layout,0,0);
        if(!hiddenTest){
            // Paint the navigation and viewport together, without a second
            // full bar repaint or an erase between the two windows.
            RedrawWindow(root,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE|RDW_UPDATENOW);
        }
        put(root,active,std::max<ULONG_PTR>(GetTickCount64(),get(prior,active)+1));
        // Don't hold the outgoing frame open for layout file I/O.
        notify();remember();
    }
    void join(HWND dest){
        if(!member(dest)||dest==root||same(dest)||get(dest,parked))return;
        if(!hiddenTest&&(!IsWindowVisible(dest)||IsIconic(dest)))return;
        auto previous=peers();
        auto g=get(dest,group);
        if(!g)return;
        put(root,group,g);
        ULONG_PTR lastOrder=0;
        for(auto h:peers())if(h!=root)lastOrder=std::max(lastOrder,get(h,order));
        put(root,order,lastOrder+1);
        take(dest);
        for(HWND h:previous)if(h!=root&&member(h))PostMessageW(h,changed,0,0);
    }
    // Do not park the only usable window on another process's promise of
    // selection. Check actual HWND bounds without messaging its UI thread.
    bool hasNavigation(HWND peer)const{
        if(!same(peer)||get(peer,parked))return false;
        if(!hiddenTest&&!IsWindowVisible(peer))return false;
        if(IsIconic(peer))return true;
        RECT client{};if(!GetClientRect(peer,&client)||client.right<1||client.bottom<1)return false;
        HWND child=nullptr;
        while((child=FindWindowExW(peer,child,L"CEC.Dock.Controls.1",nullptr))){
            if(!(GetWindowLongW(child,GWL_STYLE)&WS_VISIBLE))continue;
            RECT nav=box(child);
            MapWindowPoints(nullptr,peer,reinterpret_cast<POINT*>(&nav),2);
            if(nav.left!=0||nav.top!=0||nav.right<railWidth/2||nav.bottom<22)continue;
            if(nav.bottom==client.bottom||nav.right==client.right)return true;
            // 0.3.8 and 0.0.43 split the heading and rail into two siblings.
            HWND list=nullptr;
            while((list=FindWindowExW(peer,list,L"CEC.Dock.Controls.1",nullptr))){
                if(list==child||!(GetWindowLongW(list,GWL_STYLE)&WS_VISIBLE))continue;
                RECT side=box(list);
                MapWindowPoints(nullptr,peer,reinterpret_cast<POINT*>(&side),2);
                if(side.left==0&&side.top==nav.bottom&&side.right==nav.right&&side.bottom==client.bottom)return true;
            }
        }
        return false;
    }
    void reconcile(){
        if(!ready||removed||changing||restoring||handoff)return;
        auto v=peers();
        bool returned=false;
        if(slot.id){
            for(auto h:v)if(get(h,identity)==slot.id){
                if(get(h,updating)==restarting)return;
                returned=true;
            }
            if(!returned&&GetTickCount64()<slot.until){
                if(get(root,parked))reveal(saved.bounds,saved.maximized!=0);
                collect(false);return;
            }
            // Keep the cover above the old viewport until the incoming
            // window has painted and taken its place in the stacking order.
            if(returned&&showingSlot()&&!IsIconic(root)){
                for(auto h:v)if(get(h,identity)==slot.id&&hasNavigation(h)&&get(h,active)>get(root,active))park();
            }
            releaseSlot();
        }
        if(v.size()<2){
            pendingOwner=nullptr;
            bool wake=get(root,parked)!=0;
            put(root,request,0);put(root,pull,0);
            if(readPlacement()&&saved.key==get(root,group))put(root,active,saved.selected==appId?2:1);
            HWND above=(HWND)get(root,detached);
            put(root,detached,0);
            if(!member(above)||same(above)||get(above,parked))above=nullptr;
            if(wake){
                // A parked window may still have its old standalone bounds.
                // Keep the remaining app where the workspace was when pulled.
                if(saved.key==get(root,group))reveal(saved.bounds,saved.maximized!=0,above);
                else reveal(box(root),false,above);
            }
            const bool keepDrawer=tray&&shared()&&!tabs()&&!compact()&&!marketOpen()&&
                std::any_of(rows.begin(),rows.end(),[&](const Row& row){return row.root!=root&&!member(row.root);});
            collect();
            if(keepDrawer&&!shared()&&!marketOpen())tray->toggle();
            return;
        }
        HWND selected=v.front();
        for(auto h:v)if(get(h,active)>get(selected,active))selected=h;
        if(selected!=root&&get(selected,request)==(UINT_PTR)root){
            take(selected);return;
        }
        if(selected!=root&&get(selected,pull)==(UINT_PTR)root){
            auto r=box(selected);leave(true,{r.left+130,r.top+90});return;
        }
        if(selected!=root&&!hasNavigation(selected)){
            // A peer can be between restore and its first complete layout.
            // Stay accessible while waiting. A stuck legacy peer must not
            // trap both apps in the same saved group on every relaunch.
            if(pendingOwner!=selected){pendingOwner=selected;pendingSince=GetTickCount64();}
            if(GetTickCount64()-pendingSince>=2400){
                pendingOwner=nullptr;leave();return;
            }
            collect(false);
            if(get(root,parked))reveal(box(root));
            return;
        }
        pendingOwner=nullptr;
        if(selected!=root){
            put(root,request,0);put(root,pull,0);park();
        }else if(get(root,parked))reveal(box(root));
        else if(!same((HWND)get(root,pull)))put(root,pull,0);
        collect(false);
    }
    void choose(HWND h,bool separate){
        if(!same(h)||h==root)return;
        if(pendingOwner==h&&!hasNavigation(h)){pendingOwner=nullptr;leave();return;}
        put(root,request,separate?0:(UINT_PTR)h);
        put(root,pull,separate?(UINT_PTR)h:0);
        PostMessageW(h,changed,0,0);
    }
    void saveMode(){
        if(!hiddenTest)RegSetKeyValueW(HKEY_CURRENT_USER,profile,L"Navigation",REG_DWORD,&mode,sizeof mode);
        else WritePrivateProfileStringW(L"Fixture",L"Navigation",std::to_wstring(mode).c_str(),store.c_str());
    }
    void configure(DWORD flags){
        mode=flags&3;
        saveMode();
        transition(true);notify(true);
    }
    // The outer frame belongs to Windows. Keep the inner divider inside
    // the navigation child, even when the dock is reduced to icons.
    int frameHit(POINT p)const{
        if(p.x<0||p.y<0||p.x>=body.left||p.y>=body.bottom||IsZoomed(root))return 0;
        int edge=MulDiv(6,GetDpiForWindow(root),96);
        if(p.y<edge)return p.x<edge*2?HTTOPLEFT:HTTOP;
        if(p.y>=body.bottom-edge)return p.x<edge*2?HTBOTTOMLEFT:HTBOTTOM;
        return p.x<edge?HTLEFT:0;
    }
    void resizeDock(POINT screen){
        int next=std::clamp(dragWidth+int(std::lround((screen.x-start.x)/scale)),railWidth,maxWidth);
        if(next==inset)return;
        inset=to=next;
        size();
    }
    void finishResize(bool cancel,POINT screen){
        if(!cancel)resizeDock(screen);
        bool commit=!cancel&&inset!=dragWidth;
        pressed=hot=0;
        if(!hiddenTest&&GetCapture()==bar)ReleaseCapture();
        if(!commit){transition(false);return;}
        if(inset==railWidth)mode|=2;
        else{
            mode&=~2u;
            expanded=inset;
            DWORD value=expanded;
            if(hiddenTest)WritePrivateProfileStringW(L"Fixture",L"SidebarWidth",std::to_wstring(value).c_str(),store.c_str());
            else RegSetKeyValueW(HKEY_CURRENT_USER,profile,L"SidebarWidth",REG_DWORD,&value,sizeof value);
        }
        saveMode();
        repaint();notify();
    }
    int tabWidth() const{return std::min(219,(width-180)/std::max(1,int(rows.size())));}
    // Compress the rail spacing along with the width. Drawing and picking
    // share these metrics throughout the collapse animation and live resize.
    int railGap()const{return std::clamp((inset-railWidth)*10/26,0,10);}
    const wchar_t* heading()const{return inset>=172?L"Applications":inset>=104?L"Apps":L"";}
    int foldHeight()const{return 36+railGap()*12/10;}
    int rowStep()const{return 44+railGap();}
    int rowCenter(int i)const{return foldHeight()+i*rowStep()+rowStep()/2;}
    // Negative parts are buttons, never draggable row entries.
    static int arrowPart(int index){return -1-index;}
    Offer rowOffer(int part)const{
        const int i=-1-part;
        return i>=0&&i<int(rows.size())&&!placeholder(rows[i])&&same(rows[i].root)?
            offerFor(rows[i].root):Offer{};
    }
    POINT arrowCenter(int i)const{
        const int margin=2+railGap()*7/10,w=inset-2*margin;
        if(inset>=120)return {inset-margin-18,rowCenter(i)};
        const int size=std::min(w-8,28);
        return {margin+(w-size)/2+size-4,rowCenter(i)+size/2-4};
    }
    int arrowHit(int x,int y)const{
        if(x<0||x>=inset||y<foldHeight())return 0;
        const int i=(y-foldHeight())/rowStep();
        if(i>=int(rows.size()))return 0;
        const auto center=arrowCenter(i);
        const int radius=inset<120?9:15;
        if(abs(x-center.x)>radius||abs(y-center.y)>radius)return 0;
        return rowOffer(arrowPart(i))?arrowPart(i):0;
    }
    int partAt(POINT p)const{
        if(p.x<0||p.y<0)return 0;
        int x=int(p.x/handleScale),y=int(p.y/handleScale);
        bool side=shared()&&!tabs()&&y>=header;
        if(side&&p.x<body.left-px(3))if(int button=arrowHit(x,y-header))return button;
        if(!marketOpen()&&shared()&&!tabs()&&p.x<body.left&&p.x>=body.left-std::max(4,px(inset<60?6:8))&&p.y<body.bottom)return divider;
        return hit(side,x,side?y-header:y);
    }
    int hit(bool side,int x,int y) const{
        if(side){
            if(y<foldHeight())return fold;
            if(y>=height-header-rowStep())return pop;
            int i=(y-foldHeight())/rowStep();
            return i>=0&&i<int(rows.size())?entry+i:0;
        }
        if(x<0||y<0||y>=header)return 0;
        if(x<58)return handle;
        if(!shared())return 0;
        if(!tabs())return inset>162&&x>=inset-104?settings:0;
        if(x>=width-104)return settings;
        if(shared()&&tabs()&&x>=66&&x<66+tabWidth()*int(rows.size()))return entry+(x-66)/tabWidth();
        return 0;
    }
    void menu(bool fromHandle=false){
        HMENU m=CreatePopupMenu();
        AppendMenuW(m,MF_STRING|(!tabs()?MF_CHECKED:0),left,L"Left sidebar");
        AppendMenuW(m,MF_STRING|(tabs()?MF_CHECKED:0),top,L"Top tabs");
        AppendMenuW(m,MF_SEPARATOR,0,nullptr);
        AppendMenuW(m,MF_STRING,pop,L"Open in own window");
        POINT p{fromHandle?px(10):px((tabs()?width:inset)-104),px(header)};
        ClientToScreen(root,&p);
        UINT cmd=TrackPopupMenu(m,TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,0,root,nullptr);
        DestroyMenu(m);
        if(cmd)click(cmd);
    }
    void click(int id){
        if(id==left||id==top)configure((mode&2)|(id==top?1:0));
        else if(id==fold&&marketOpen())tray->toggle();
        else if(id==fold)configure(mode^2);
        else if(id==handle&&tray&&!covered()&&!gripClick){
            if(shared()&&!tabs()&&!marketOpen()&&!tray->hasOtherProducts())configure(mode^2);
            else tray->toggle();
        }
        else if(shared()&&(id==handle||id==settings))menu(id==handle);
        else if(id==pop){auto r=box(root);leave(true,{r.left+150,r.top+100});}
        else if(id>=entry&&id-entry<int(rows.size())){
            auto& r=rows[id-entry];
            if(slot.id&&(placeholder(r)||r.root==root)){
                put(root,highlighted,placeholder(r)?slot.id:0);
                updateSurface();repaint();remember();
            }else choose(r.root,false);
        }
    }
    bool detach=false;
    static RECT zoneRect(RECT r,int edge,float dpi){
        LONG y=std::min(r.bottom,r.top+LONG(std::lround(76*dpi)));
        if(edge==top)r.bottom=y;
        else{r.top=y;r.right=std::min(r.right,r.left+LONG(std::lround(144*dpi)));}
        return r;
    }
    static int dropEdge(RECT r,POINT p,float dpi){
        for(int edge:{top,left})if(PtInRectSafe(zoneRect(r,edge,dpi),p))return edge;
        return 0;
    }
    void paintHint(Graphics& g,int edge,int w,int h,bool selected);
    void showHints(HWND dest,int edge);
    void target(HWND next,int edge=0){
        if(next==candidate&&zone==edge&&(!next||EqualBounds(next)))return;
        candidate=next;zone=edge;
        showHints(next,edge);repaint();
    }
    bool EqualBounds(HWND h)const{auto r=box(h);return EqualRect(&shown,&r);}
    // Find the first visible window under the pointer, ignoring the moving
    // window itself. WindowFromPoint alone sees only the caption being moved.
    HWND destination(POINT p)const{
        for(HWND h=GetTopWindow(nullptr);h;h=GetWindow(h,GW_HWNDNEXT)){
            if(h==root||h==hints[0]||h==hints[1]||!IsWindowVisible(h)||IsIconic(h)
                ||!PtInRectSafe(box(h),p))continue;
            if(GetWindowLongPtrW(h,GWL_EXSTYLE)&WS_EX_TRANSPARENT)continue;
            return member(h)&&!same(h)&&!get(h,parked)?h:nullptr;
        }
        return nullptr;
    }
    HWND guideTarget()const{
        // Show guides as soon as movement starts, including before entering a
        // peer. Do not flash guides over a covered or minimized application.
        auto visible=[&](HWND h){
            if(!h||h==root||!member(h)||same(h)||!IsWindowVisible(h)||IsIconic(h)||get(h,parked))return false;
            auto r=box(h);
            LONG pad=MulDiv(32,GetDpiForWindow(h),96);
            return destination({(r.left+r.right)/2,r.top+pad})==h&&
                   destination({r.left+pad,(r.top+r.bottom)/2})==h;
        };
        if(visible(candidate))return candidate;
        for(auto h:peers(true))if(visible(h))return h;
        return nullptr;
    }
    bool faded=false,addedLayer=false;
    COLORREF originalKey=0;
    BYTE originalAlpha=255;
    DWORD originalFlags=0;
    void restoreOpacity(){
        if(!faded)return;
        faded=false;
        if(addedLayer){
            SetWindowLongPtrW(root,GWL_EXSTYLE,GetWindowLongPtrW(root,GWL_EXSTYLE)&~LONG_PTR(WS_EX_LAYERED));
            RedrawWindow(root,nullptr,nullptr,RDW_INVALIDATE|RDW_FRAME|RDW_ALLCHILDREN);
        }else SetLayeredWindowAttributes(root,originalKey,originalAlpha,originalFlags);
    }
    void fade(){
        if(faded)return;
        auto style=GetWindowLongPtrW(root,GWL_EXSTYLE);
        addedLayer=(style&WS_EX_LAYERED)==0;
        originalFlags=0;originalKey=0;originalAlpha=255;
        if(addedLayer){
            SetWindowLongPtrW(root,GWL_EXSTYLE,style|WS_EX_LAYERED);
            if(!(GetWindowLongPtrW(root,GWL_EXSTYLE)&WS_EX_LAYERED))return;
        }else if(!GetLayeredWindowAttributes(root,&originalKey,&originalAlpha,&originalFlags)){
            // Do not interfere with an app that owns a per-pixel layered surface.
            return;
        }
        faded=true;
        BYTE alpha=BYTE(MulDiv(originalFlags&LWA_ALPHA?originalAlpha:255,75,100));
        if(!SetLayeredWindowAttributes(root,originalKey,alpha,originalFlags|LWA_ALPHA))restoreOpacity();
    }
    static LPARAM packedPoint(POINT p){
        return LPARAM((ULONGLONG(DWORD(p.y))<<32)|DWORD(p.x));
    }
    static POINT unpackPoint(LPARAM l){return {LONG(DWORD(l)),LONG(DWORD(ULONGLONG(l)>>32))};}
    bool clearOfStrip(POINT p)const{
        ScreenToClient(root,&p);
        int margin=px(14);
        if(p.x<-margin||p.y<-margin||p.x>=body.right+margin||p.y>=body.bottom+margin)return true;
        return tabs()?p.y>=body.top+margin:p.x>=body.left+margin;
    }
    // Keep the detached window at the front of the normal window band. The
    // source still owns pointer capture. Never activate or pin either app.
    void positionFloat(int x,int y,int w,int h,UINT flags){
        HWND after=HWND_TOP;
        flags|=SWP_NOACTIVATE|SWP_NOOWNERZORDER;
        if(!(flags&SWP_NOSIZE))flags|=SWP_SHOWWINDOW;
        if(hiddenTest){
#ifdef CEC_DOCK_OBSERVE_FLOAT
            CEC_DOCK_OBSERVE_FLOAT(root,after,flags);
#endif
            flags=(flags&~SWP_SHOWWINDOW)|SWP_NOZORDER;
        }
        SetWindowPos(root,after,x,y,w,h,flags);
    }
    void follow(POINT p,HWND fixtureTarget=nullptr){
        if(!floating.source)return;
        floating.pointer=p;
        positionFloat(p.x-floating.offset.x,p.y-floating.offset.y,0,0,SWP_NOSIZE);
        HWND under=hiddenTest?fixtureTarget:destination(p);
        // Crossing a zone while leaving the original strip must not cause an
        // immediate snap back. Arm it after clearing the zone or returning.
        if(!floating.returnReady){
            POINT q{p.x-floating.home.left,p.y-floating.home.top};
            if(!dropEdge(floating.home,p,scale)||(tabs()?q.y<px(48):q.x<px(58)))
                floating.returnReady=true;
        }
        if(under&&(!member(under)||get(under,parked)||(get(under,group)==floating.key&&!floating.returnReady)))under=nullptr;
        if(under)target(under,dropEdge(box(under),p,GetDpiForWindow(under)/96.f));
        else{
            auto hint=hiddenTest?nullptr:guideTarget();
            if(hint&&!floating.returnReady&&get(hint,group)==floating.key)hint=nullptr;
            target(hint);
        }
    }
    void startFloat(HWND source,POINT p){
        if(floating.source||!same(source)||!shared())return;
        auto old=peers();
        auto frame=box(source);
        bool parkedHere=get(root,parked)!=0;
        if(!parkedHere)remember();
        floating={source,get(root,group),get(root,order),get(root,active),frame,
                  IsZoomed(source)!=FALSE,false,{px(56),px(22)},p};
        // Keep the live document and HWND. Switch only its visual membership.
        clearGroup();put(root,group,fresh());
        changing=true;
        if(!hiddenTest&&(IsZoomed(root)||IsIconic(root)))ShowWindow(root,SW_SHOWNOACTIVATE);
        LONG widthPx=std::min(frame.right-frame.left,LONG(px(1180)));
        LONG heightPx=std::min(frame.bottom-frame.top,LONG(px(810)));
        fade();
        positionFloat(p.x-floating.offset.x,p.y-floating.offset.y,widthPx,heightPx,0);
        changing=false;
        collect(false);
        for(auto h:old)if(h!=root&&member(h)){
            // The other process may wake after the final pointer event.
            if(old.size()==2&&!parkedHere&&get(h,parked))put(h,detached,(ULONG_PTR)root);
            PostMessageW(h,changed,0,0);
        }
        if(source!=root)SetTimer(bar,ownerCheck,350,nullptr);
        follow(p);
    }
    void endFloat(bool cancel){
        if(!floating.source)return;
        auto prior=floating;
        auto dest=candidate;int edge=zone;
        KillTimer(bar,ownerCheck);
        floating={};target(nullptr);restoreOpacity();
        if(removed)return;
        if(cancel){
            HWND original=nullptr;
            for(auto h:peers(true))if(h!=root&&get(h,group)==prior.key){original=h;break;}
            if(original){
                if(get(original,detached)==(ULONG_PTR)root)put(original,detached,0);
                put(root,group,prior.key);put(root,order,prior.slot);
                if(prior.source==root){
                    put(root,active,std::max(prior.selection,get(original,active)+1));
                    if(hiddenTest)SetWindowPos(root,nullptr,prior.home.left,prior.home.top,
                        prior.home.right-prior.home.left,prior.home.bottom-prior.home.top,
                        SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER);
                    else reveal(prior.home,prior.maximized);
                }else put(root,active,0);
                reconcile();notify();return;
            }
        }
        if(!cancel&&dest&&edge&&member(dest)&&!get(dest,parked)&&!same(dest)){
            configure(edge==top?1:0);join(dest);
        }else if(!cancel)positionFloat(0,0,0,0,SWP_NOMOVE|SWP_NOSIZE);
        remember();
    }
    void startTear(POINT p){
        if(!same(dragged))return;
        // The same child remains mounted and owns capture through tear-off.
        detach=true;
        if(dragged==root)startFloat(root,p);
        else{
            put(root,tearing,(UINT_PTR)dragged);
            PostMessageW(dragged,tearBegin,(WPARAM)root,packedPoint(p));
        }
    }
    int dropIndex=-1,dragOffset=0;
    bool sorting()const{
        int i=pressed-entry;
        return moving&&!detach&&!slot.id&&!handoff&&i>=0&&i<int(rows.size())&&rows[i].root==dragged;
    }
    void previewOrder(POINT p){
        if(!sorting())return;
        int index=pressed-entry,count=int(rows.size());
        int step=tabs()?tabWidth():rowStep();
        int delta=int(std::lround((tabs()?p.x-start.x:p.y-start.y)/scale));
        dragOffset=std::clamp(delta,-index*step,(count-1-index)*step);
        ScreenToClient(bar,&p);
        int x=int(p.x/scale),y=int(p.y/scale);
        int part=hit(!tabs(),x,tabs()?y:y-header);
        dropIndex=p.x>=0&&p.y>=0&&x<(tabs()?width:inset)&&part>=entry&&part-entry<count?part-entry:-1;
        repaint();
    }
    void commitOrder(HWND source,int index){
        if(index<0||index>=int(rows.size())||!same(source))return;
        vector<DWORD> ids;
        for(const auto& r:rows){
            if(!same(r.root)||!r.id||get(r.root,identity)!=r.id||
               std::find(ids.begin(),ids.end(),r.id)!=ids.end())return;
            ids.push_back(r.id);
        }
        moveApp(ids,DWORD(get(source,identity)),rows[index].id);
    }
    void track(POINT p,HWND under){
        if(pressed==divider){resizeDock(p);return;}
        if(!dragged)return;
        if(!moving&&abs(p.x-start.x)+abs(p.y-start.y)<px(7))return;
        if(!caption&&pressed>=entry){
            moving=true;
            if(!detach){
                if(shared()&&clearOfStrip(p)){dropIndex=-1;dragOffset=0;startTear(p);}
                else if(shared())previewOrder(p);
            }else if(dragged==root)follow(p);
            else if(member(dragged))PostMessageW(dragged,tearMove,(WPARAM)root,packedPoint(p));
            return;
        }
        moving=true;
        if(dragged==root&&under&&member(under)&&!same(under)&&under!=root&&!get(under,parked)){
            auto r=box(under);
            target(under,dropEdge(r,p,GetDpiForWindow(under)/96.f));
        }else target(!hiddenTest&&!shared()&&dragged==root?guideTarget():nullptr);
    }
    // A real press on the grip belongs to the top-level caption. Let Windows
    // own the move loop, including maximize restore, snapping and cancellation.
    // Only a tab or sidebar entry uses the separate tear-off gesture.
    bool beginPress(int id,POINT screen){
        hot=id;
        if(id==handle){
            handleClick=shared()||tray!=nullptr;
            POINT local=screen;ScreenToClient(bar,&local);
            gripClick=shared()&&(tabs()||inset>=60)&&local.x<18*handleScale;
            repaint();
            return true;
        }
        pressed=id;start=screen;
        heldOffer=rowOffer(id);
        if(id==divider){
            KillTimer(bar,animate);started=0;
            dragWidth=inset;
        }
        if(id>=entry&&id-entry<int(rows.size())&&!placeholder(rows[id-entry]))dragged=rows[id-entry].root;
        repaint();
        return false;
    }
    void captionMove(POINT p,HWND under){
        handleClick=false;
        if(pressed||restoring)return;
        if(!caption){caption=true;dragged=root;start=p;moving=true;fade();}
        if(shared())return;
        track(p,under);
    }
    static bool PtInRectSafe(RECT r,POINT p){return PtInRect(&r,p)!=FALSE;}
    void finish(bool cancel,POINT p={},int up=0){
        if(pressed==divider){finishResize(cancel,p);return;}
        int drop=sorting()?dropIndex:-1;
        dropIndex=-1;dragOffset=0;
        if(pressed>=entry&&moving)hot=0;
        HWND app=dragged,dest=candidate;
        bool drag=moving,split=detach;int edge=zone;caption=false;
        auto id=pressed;
        auto held=heldOffer;heldOffer={};
        pressed=0;dragged=nullptr;moving=detach=false;
        if(split){
            if(app==root)endFloat(cancel);
            else if(member(app))PostMessageW(app,cancel?tearCancel:tearDrop,(WPARAM)root,packedPoint(p));
        }
        target(nullptr);
        restoreOpacity();
        if(!hiddenTest&&GetCapture()==bar)ReleaseCapture();
        repaint();
        if(cancel||split)return;
        if(id<0){if(id==up&&!drag)releaseOffer(held,rowOffer(up));return;}
        if(!drag){if(id==up)click(id);return;}
        if(id>=entry){commitOrder(app,drop);return;}
        if(dest&&edge&&member(dest)&&!same(dest)&&!get(dest,parked)){
            configure(edge==top?1:0);
            join(dest);
        }
    }
    void paint(HWND h,HDC dc);
    static LRESULT CALLBACK child(HWND h,UINT m,WPARAM w,LPARAM l);
    static LRESULT CALLBACK parent(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data);
    bool attach(HWND win,DWORD id,UINT_PTR test=0);
    void remove();
};
}


namespace cec {
// The title strip and rail share CEC's dark controls, hot-pink mode switch
// and cyan selection color. Draw in logical pixels to keep the hit map stable.
void Dock::updateSurface(){
    if(!covered()||removed){
        if(cover&&(GetWindowLongW(cover,GWL_STYLE)&WS_VISIBLE))ShowWindow(cover,SW_HIDE);
        return;
    }
    if(tray&&tray->open)tray->toggle();
    if(!cover){
        cover=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_CLIPSIBLINGS|SS_NOTIFY,0,0,1,1,
            root,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!cover||!SetWindowSubclass(cover,coverProc,2,(DWORD_PTR)this)){
            if(cover)DestroyWindow(cover);
            cover=nullptr;return;
        }
    }
    frontHandle();
    SetWindowPos(cover,bar,body.left,body.top,body.right-body.left,body.bottom-body.top,
        SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOCOPYBITS);
    InvalidateRect(cover,nullptr,FALSE);
}
void Dock::refreshDial(){
    bool spin=false;
    for(auto& r:rows){
        const auto stage=phase(r);
        if(stage&&stage!=staged){spin=true;break;}
    }
    BOOL effects=TRUE;
    if(spin&&shared()&&!get(root,parked)&&
        (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&effects,0)||effects))
        SetTimer(bar,dialTick,50,nullptr);
    else KillTimer(bar,dialTick);
    repaint();
}
void Dock::updateStage(UINT stage){
    if(removed||stage>restarting||handoff)return;
    // A completed recheck may replace the version without changing the icon.
    if(get(root,updating)==stage){
        if(stage==staged&&onOffer)put(root,offerKey,fresh());
        return;
    }
    put(root,offerKey,stage==staged&&onOffer?fresh():0);
    put(root,updating,stage);
    updateSurface();refreshDial();
    if(marketOpen())InvalidateRect(tray->panel,nullptr,FALSE);
    if(stage==restarting){
        remember();handoff=true;
        if(!hiddenTest&&cover&&covered())RedrawWindow(cover,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
    }
    for(auto h:peers()){
        if(h==root)continue;
        if(stage==restarting){
            // An accepted installer handoff is the only operation that can
            // retain an absent member. A crash or ordinary close is unchanged.
            DWORD_PTR ignored=0;
            SendMessageTimeoutW(h,reserveSlot,(WPARAM)root,0,SMTO_ABORTIFHUNG|SMTO_BLOCK,450,&ignored);
        }else PostMessageW(h,changed,3,0);
    }
}
void Dock::reserve(HWND sender){
    if(slot.id||handoff)return;
    auto it=std::find_if(rows.begin(),rows.end(),[&](const Row& r){return r.root==sender;});
    if(it==rows.end())return;
    DWORD id=DWORD(get(sender,identity));
    if(!id||id==appId)return;
    bool current=!get(sender,parked);
    slot={id,get(root,group),size_t(it-rows.begin()),it->label,it->icon,
          GetTickCount64()+180000};
    put(root,holding,id);put(root,highlighted,current?id:0);
    if(!get(root,active))put(root,active,1);
    if(current&&get(root,parked)){
        updateSurface();
        reveal(box(sender),IsZoomed(sender)!=FALSE,sender);
        size();
        if(!hiddenTest)RedrawWindow(root,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    }
    updateSurface();refreshDial();
}
bool Dock::prepareResume(){
    if(!readPlacement())return false;
    for(auto h:peers(true)){
        if(h==root||get(h,group)!=saved.key||get(h,holding)!=appId)continue;
        resumeOwner=h;
        put(root,group,(ULONG_PTR)saved.key);put(root,order,saved.slot);
        put(root,parked,1);put(root,active,1);
        // Size the renderer before its first frame. No enumeration by other
        // apps until the host explicitly reports its content is ready.
        auto r=box(h);
        if(!IsIconic(h))SetWindowPos(root,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,
            SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER);
        collect(false);return true;
    }
    return false;
}
void Dock::resumeReady(){
    HWND owner=resumeOwner;
    if(!owner)return;
    resumeOwner=nullptr;
    if(!same(owner)||get(owner,holding)!=appId){
        reveal(saved.bounds,saved.maximized!=0);restore();return;
    }
    restoring=false;
    put(root,mark,domain);
    if(get(owner,highlighted)==appId&&!IsIconic(owner)){
        take(owner);
    }else{
        // The user switched away during installation. Stay behind that app.
        put(root,active,0);
        collect(false);notify();
    }
}
namespace style {
const Color white(247,246,255),soft(189,187,211),faint(150,149,181),
    ice(105,229,255),pink(255,26,147),edge(54,53,79),air(0,0,0,0);

void curve(GraphicsPath& p,int x,int y,int w,int h,int radius){
    int d=std::min({w,h,2*radius});
    if(d<2){p.AddRectangle(Rect(x,y,w,h));return;}
    p.AddArc(x,y,d,d,180,90);p.AddArc(x+w-d,y,d,d,270,90);
    p.AddArc(x+w-d,y+h-d,d,d,0,90);p.AddArc(x,y+h-d,d,d,90,90);p.CloseFigure();
}
void fill(Graphics& g,int x,int y,int w,int h,int radius,Color a,Color b,Color line=air){
    if(w<1||h<1)return;
    GraphicsPath p;curve(p,x,y,w,h,radius);
    LinearGradientBrush brush(Point(x,y-1),Point(x,y+h+1),a,b);
    g.FillPath(&brush,&p);
    if(line.GetA()){Pen border(line);g.DrawPath(&border,&p);}
}
void line(Graphics& g,Color c,float x,float y,float u,float v,float weight=1.f){
    Pen p(c,weight);p.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
    g.DrawLine(&p,x,y,u,v);
}
void glow(Graphics& g,int x,int y,int rx,int ry,Color c){
    GraphicsPath ellipse;ellipse.AddEllipse(x-rx,y-ry,rx*2,ry*2);
    PathGradientBrush b(&ellipse);b.SetCenterColor(c);
    Color transparent(0,c.GetR(),c.GetG(),c.GetB());int n=1;
    b.SetSurroundColors(&transparent,&n);g.FillPath(&b,&ellipse);
}
void spectrum(Graphics& g,int x,int y,int w,int h,BYTE alpha){
    if(w<=0)return;
    LinearGradientBrush b(Point(x,y),Point(x+w,y),pink,ice);
    Color colors[]={Color(alpha,255,26,147),Color(alpha,162,89,255),Color(alpha,63,169,255)};
    REAL stops[]={0,.49f,1};b.SetInterpolationColors(colors,stops,3);
    g.FillRectangle(&b,x,y,w,h);
}
void button(Graphics& g,int x,int y,int w,int h,bool over,bool accent=false,bool down=false){
    int r=8;
    if(accent||over){
        for(int i=4;i>0;i--){
            GraphicsPath halo;curve(halo,x-i,y-i,w+2*i,h+2*i,r+i);
            Pen p(Color(BYTE((5-i)*(accent?8:5)),255,26,147),1.5f);g.DrawPath(&p,&halo);
        }
    }
    if(!down)fill(g,x,y+2,w,h,r,Color(91,0,0,0),Color(150,0,0,0));
    Color a=accent?Color(255,63,167):over?Color(48,45,76):Color(34,34,55);
    Color b=accent?Color(179,0,98):over?Color(29,27,48):Color(19,19,35);
    fill(g,x,y,w,h,r,down?b:a,down?a:b,accent?Color(255,121,193):over?Color(165,64,125):Color(67,66,93));
    if(!down)line(g,Color(accent?85:24,255,255,255),float(x+7),float(y+1),float(x+w-7),float(y+1));
}
void grip(Graphics& g,int x,int y,Color c){
    SolidBrush b(c);
    for(int i=0;i<2;i++)for(int j=-1;j<=1;j++)g.FillEllipse(&b,x+4*i-1,y+4*j-1,2,2);
}
void windowIcon(Graphics& g,int y,bool reverse,bool dots=true){
    if(dots)grip(g,10,y,soft);
    fill(g,30,y-10,18,15,3,Color(16,45,64),Color(12,19,36),ice);
    fill(g,30,y-10,18,4,1,ice,ice);
    fill(g,20,y-1,14,11,2,Color(73,19,60),Color(33,13,37),pink);
    fill(g,20,y-1,14,3,1,Color(255,84,170),pink);
    float d=reverse?-1.f:1.f,x=34+d*7,b=y-d*4+2;
    for(int i=0;i<2;i++){
        Color ink=i?white:Color(9,10,31);float w=i?2.1f:5.f;
        line(g,ink,x,b,x-14*d,b+8*d,w);line(g,ink,x,b,x-6*d,b-d,w);line(g,ink,x,b,x-2*d,b+6*d,w);
    }
}
void gear(Graphics& g,float x,float y,Color c){
    Pen p(c,1.55f);g.DrawEllipse(&p,x-6,y-6,12.f,12.f);g.DrawEllipse(&p,x-2,y-2,4.f,4.f);
    for(int i=0;i<8;i++){
        float a=i*.78539816f,u=cosf(a),v=sinf(a);
        line(g,c,x+6*u,y+6*v,x+7.7f*u,y+7.7f*v,2.2f);
    }
}
void wallpaper(Graphics& g,int w,int h,int count){
    fill(g,0,0,w,h,0,Color(16,16,32),Color(9,9,20));
    glow(g,0,94,205,216,Color(27,126,66,233));
    // A small echo of the Backgrounds horizon, confined to unused space.
    if(h-count*54>236&&w>=160){
        int y=h-114;
        glow(g,15,y,194,100,Color(39,222,12,143));
        glow(g,w-10,y-24,167,131,Color(46,74,71,236));
        for(int j=0;j<21;j++){
            BYTE t=BYTE(129-5*j);
            LinearGradientBrush brush(Point(0,y),Point(w,y),Color(t,245,40,150),Color(t,73,196,250));
            Color colors[]={Color(t,255,40,150),Color(t,168,78,255),Color(t,81,192,252)};
            REAL stops[]={0,.52f,1};brush.SetInterpolationColors(colors,stops,3);
            Pen stroke(&brush,j==0?1.35f:.85f);
            g.DrawBezier(&stroke,-6,y+15+j*2,68,y-74+j*6,w-64,y+97-j*2,w+5,y-38+j*3);
        }
        for(int j=0;j<35;j++){
            int xx=(67*j*j+19*j+45)%w,yy=y-9-(j*39+j*j*13)%98;
            SolidBrush dot(Color(BYTE(32+(j*47)%86),178,174,247));g.FillEllipse(&dot,xx,yy,1+(j%13==0),1+(j%13==0));
        }
    }
}
// Fade only the backdrop into the adjacent app. Controls and icons are
// painted afterwards so even a 40px rail keeps its full contrast.
void blendEdge(Graphics& g,int width,int height,Color target){
    int span=std::clamp(width/3,16,72);
    int x=width-span;
    LinearGradientBrush wash(Point(x,0),Point(width,0),air,target);
    wash.SetWrapMode(WrapModeTileFlipX);
    auto tint=[&](BYTE alpha){return Color(alpha,target.GetR(),target.GetG(),target.GetB());};
    Color stops[]={tint(0),tint(35),tint(175),target,target};
    REAL pos[]={0,.25f,.63f,.96f,1.f};
    wash.SetInterpolationColors(stops,pos,5);
    g.FillRectangle(&wash,x,0,span,height);
    SolidBrush finish(target);
    g.FillRectangle(&finish,width-1,0,3,height);
}
}
void Dock::paintHint(Graphics& g,int which,int w,int h,bool selected){
    using namespace style;
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    bool horizontal=which==top;
    Color rim=selected?Color(255,118,219,255):Color(205,162,154,254);
    int x=9,y=horizontal?9:2,b=w-10,d=h-10,cx=w/2,cy=h/2;
    // The luminous edge and wireframe show the footprint without hiding the app.
    fill(g,x,y,b-x,d-y,14,Color(selected?218:191,23,24,57),Color(selected?208:166,8,11,35),rim);
    glow(g,cx,cy,horizontal?210:68,horizontal?27:135,Color(selected?108:48,35,174,239));
    if(horizontal)spectrum(g,x+18,y,b-x-36,selected?3:2,239);
    else{
        LinearGradientBrush tint(Point(0,y+15),Point(0,d-15),pink,ice);
        g.FillRectangle(&tint,x,y+15,selected?3:2,d-y-30);
    }
    if(horizontal)fill(g,cx-106,cy-25,212,50,11,Color(241,24,32,64),Color(246,13,18,41),Color(98,110,187,244));
    else fill(g,cx-57,cy-68,114,113,11,Color(241,24,32,64),Color(246,13,18,41),Color(98,110,187,244));
    int ix=horizontal?cx-87:cx-21,iy=horizontal?cy-15:cy-55;
    fill(g,ix,iy,42,30,5,Color(255,13,18,40),Color(240,17,19,37),ice);
    for(int i=0;i<3;++i){
        int u=ix+4+(horizontal?12*i:0),v=iy+4+(horizontal?0:8*i);
        auto color=i==0?pink:ice;
        fill(g,u,v,horizontal?10:8,horizontal?7:6,2,color,color);
    }
    auto label=[&](const wchar_t* value,int tx,int ty,int size,Color c){
        bool custom=faces&&!faces->names[0].empty();
        Font font(custom?faces->names[0].c_str():L"Segoe UI",REAL(size),FontStyleRegular,UnitPixel,
                  custom?&faces->collection:nullptr);
        StringFormat format;format.SetAlignment(StringAlignmentCenter);format.SetLineAlignment(StringAlignmentCenter);
        SolidBrush brush(c);g.DrawString(value,-1,&font,PointF(REAL(tx),REAL(ty)),&format,&brush);
    };
    label(horizontal?L"Top tabs":L"Left sidebar",horizontal?cx+26:cx,horizontal?cy-9:cy,17,white);
    label(selected?L"Release to dock":L"Drop here",horizontal?cx+26:cx,horizontal?cy+11:cy+22,13,ice);
}
void Dock::showHints(HWND dest,int edge){
    shown=dest?box(dest):RECT{};
    if(hiddenTest)return;
    float dpi=dest?GetDpiForWindow(dest)/96.f:1.f;
    for(int which:{left,top}){
        HWND& popup=hints[which-left];
        if(!dest){
            if(popup)DestroyWindow(popup);
            popup=nullptr;continue;
        }
        auto r=zoneRect(shown,which,dpi);
        SIZE sizePx{r.right-r.left,r.bottom-r.top};
        if(sizePx.cx<1||sizePx.cy<1)continue;
        if(!popup)popup=CreateWindowExW(WS_EX_LAYERED|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TRANSPARENT,
            L"STATIC",L"",WS_POPUP,0,0,0,0,root,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!popup)continue;
        BITMAPINFO info{};auto& bi=info.bmiHeader;
        bi.biSize=sizeof bi;bi.biWidth=sizePx.cx;bi.biHeight=-sizePx.cy;bi.biPlanes=1;bi.biBitCount=32;
        HDC dc=CreateCompatibleDC(nullptr);
        void* bits=nullptr;HBITMAP dib=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(dib&&dc){
            auto old=SelectObject(dc,dib);
            {
                Bitmap image(sizePx.cx,sizePx.cy,sizePx.cx*4,PixelFormat32bppPARGB,(BYTE*)bits);
                Graphics g(&image);g.Clear(style::air);g.ScaleTransform(dpi,dpi);
                paintHint(g,which,int(sizePx.cx/dpi),int(sizePx.cy/dpi),which==edge);
            }
            POINT pos{r.left,r.top},origin{};
            BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
            if(UpdateLayeredWindow(popup,nullptr,&pos,&sizePx,dc,&origin,0,&blend,ULW_ALPHA)&&!IsWindowVisible(popup))
                ShowWindow(popup,SW_SHOWNOACTIVATE);
            SelectObject(dc,old);
        }
        if(dib)DeleteObject(dib);
        if(dc)DeleteDC(dc);
    }
}
// A static download arrow belongs to the title, leaving the app icon clear.
// On the icon-only rail the smaller disc sits on the lower right corner.
static void readyArrow(Graphics& g,int x,int y,bool compact=false,bool hover=false,bool down=false){
    const auto previous=g.Save();
    g.TranslateTransform(REAL(x),REAL(y));
    if(compact)g.ScaleTransform(.76f,.76f);
    if(hover||down){
        SolidBrush halo(Color(down?105:52,95,246,153));
        g.FillEllipse(&halo,-13.f,-13.f,26.f,26.f);
    }
    const Color mint=down?Color(9,38,34):hover?Color(148,255,193):Color(95,246,153);
    SolidBrush backing(down?Color(95,246,153):Color(9,38,34));
    g.FillEllipse(&backing,-9.f,-9.f,18.f,18.f);
    Pen stroke(mint,compact?2.15f:1.8f);
    stroke.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
    stroke.SetLineJoin(LineJoinRound);
    g.DrawEllipse(&stroke,-8.4f,-8.4f,16.8f,16.8f);
    g.DrawLine(&stroke,0.f,-4.f,0.f,3.6f);
    PointF head[]={{-3.5f,.6f},{0.f,4.1f},{3.5f,.6f}};
    g.DrawLines(&stroke,head,3);
    g.Restore(previous);
}
// Never present elapsed time as a percentage of an MSI transaction.
static void drawDial(Graphics& g,int x,int y,int size,UINT state){
    using namespace style;
    float d=float(size);
    SolidBrush shade(Color(188,10,11,27));
    g.FillEllipse(&shade,float(x),float(y),d,d);
    Pen track(Color(215,37,85,69),2.f);
    g.DrawEllipse(&track,x+1.5f,y+1.5f,d-3,d-3);
    LinearGradientBrush color(Point(x,y),Point(x+size,y+size),Color(148,255,193),Color(55,206,148));
    Pen rim(&color,2.6f);rim.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
    float angle=float(GetTickCount64()%1400)*360/1400-90;
    g.DrawArc(&rim,x+1.5f,y+1.5f,d-3,d-3,angle,state==downloading?138.f:272.f);
}
void Dock::paintCover(HDC dc){
    using namespace style;
    RECT r{};GetClientRect(cover,&r);
    Graphics g(dc);g.Clear(Color(21,22,32));
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.ScaleTransform(scale,scale);
    int x=int(r.right/(2*scale)),y=int(r.bottom/(2*scale));
    wstring name=slot.label;
    HICON markIcon=slot.icon.get();
    if(!slot.id)for(auto& item:rows)if(item.root==root){name=item.label;markIcon=item.icon.get();}
    glow(g,x-34,y-48,218,162,Color(29,20,121,85));
    glow(g,x+30,y-40,142,128,Color(19,95,246,153));
    if(markIcon){
        HDC dest=g.GetHDC();
        DrawIconEx(dest,px(x-23),px(y-66),markIcon,px(46),px(46),0,nullptr,DI_NORMAL);
        g.ReleaseHDC(dest);
    }
    bool branded=faces&&!faces->names[1].empty();
    Font font(branded?faces->names[1].c_str():L"Segoe UI",23.f,branded?FontStyleRegular:FontStyleBold,
              UnitPixel,branded?&faces->collection:nullptr);
    Font detailFont(L"Segoe UI",14.f,FontStyleRegular,UnitPixel);
    StringFormat fmt;fmt.SetAlignment(StringAlignmentCenter);
    SolidBrush title(Color(233,234,244)),detailInk(Color(95,246,153));
    g.DrawString(name.c_str(),-1,&font,PointF(REAL(x),REAL(y-7)),&fmt,&title);
    g.DrawString(L"Updating\x2026",-1,&detailFont,PointF(REAL(x),REAL(y+27)),&fmt,&detailInk);
    line(g,Color(190,95,246,153),float(x-38),float(y+62),float(x+38),float(y+62),2.f);
}
LRESULT CALLBACK Dock::coverProc(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data){
    auto& a=*(Dock*)data;
    if(m==WM_ERASEBKGND)return 1;
    if(m==WM_PAINT){PAINTSTRUCT ps{};auto dc=BeginPaint(h,&ps);a.paintCover(dc);EndPaint(h,&ps);return 0;}
    if(m==WM_PRINTCLIENT&&w){a.paintCover(HDC(w));return 0;}
    if(m==WM_NCHITTEST){
        POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};ScreenToClient(h,&p);
        if(!IsZoomed(a.root)){
            RECT client{};GetClientRect(h,&client);
            int border=MulDiv(6,GetDpiForWindow(a.root),96);
            if((!a.body.left&&p.x<border)||p.x>=client.right-border||
               (!a.body.top&&p.y<border)||p.y>=client.bottom-border)return HTTRANSPARENT;
        }
        return HTCLIENT;
    }
    if(m==WM_NCDESTROY){RemoveWindowSubclass(h,coverProc,2);a.cover=nullptr;}
    return DefSubclassProc(h,m,w,l);
}
void Dock::paint(HWND h,HDC dc){
    using namespace style;
    RECT r{};GetClientRect(h,&r);
    if(!r.right||!r.bottom)return;
    Bitmap bitmap(r.right,r.bottom,PixelFormat32bppRGB);
    Graphics g(&bitmap);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.ScaleTransform(handleScale,handleScale);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    auto text=[&](const wstring& s,int x,int y,int limit,Color c,int size=14,int kind=0){
        if(limit<8)return;
        bool custom=faces&&!faces->names[kind].empty();
        Font font(custom?faces->names[kind].c_str():kind==2?L"Consolas":L"Segoe UI",REAL(size),
                  !custom&&kind==1?FontStyleBold:FontStyleRegular,UnitPixel,custom?&faces->collection:nullptr);
        Font fallback(L"Segoe UI",REAL(size),kind==1?FontStyleBold:FontStyleRegular,UnitPixel);
        SolidBrush b(c);StringFormat fmt(StringFormat::GenericTypographic());
        fmt.SetLineAlignment(StringAlignmentCenter);fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        g.DrawString(s.c_str(),-1,font.GetLastStatus()==Ok?&font:&fallback,RectF(REAL(x),REAL(y-16),REAL(limit),32),&fmt,&b);
    };
    bool side=shared()&&!tabs();
    auto down=[&](int id){return pressed==id&&hot==id&&!moving;};
    if(!shared()){
        g.Clear(appId==1?Color(16,16,33):Color(14,15,29));
        int shift=down(handle);
        if(hot==handle||moving)button(g,4,3+shift,52,33,true,false,shift!=0);
        windowIcon(g,20+shift,false);
    }else{
        int span=tabs()?width:inset;
        g.Clear(Color(10,10,21));
        fill(g,0,0,span+2,header,0,Color(21,20,40),Color(10,10,21));
        glow(g,8,0,284,98,Color(44,121,55,201));
        spectrum(g,0,header-1,span,1,157);
        if(side)blendEdge(g,span,header,appId==1?Color(17,17,34):Color(14,15,29));
        // At minimum workspace width, fit the grip and settings button
        // into the shorter header without shifting the application list.
        auto headerTransform=g.Save();
        float fit=std::min(1.f,header/40.f);
        g.TranslateTransform(0,header*.5f*(1-fit));
        g.ScaleTransform(1,fit);
        int shift=down(handle)+header/2-24;
        if(side&&span<60){
            int mid=24+shift;
            button(g,3,mid-15,span-6,30,hot==handle||moving,false,down(handle));
            g.TranslateTransform(REAL(span/2-34),0);
            windowIcon(g,mid,true,false);
        }else{
            button(g,4,7+shift,52,33,hot==handle||moving,false,down(handle));
            windowIcon(g,24+shift,true);
        }
        if(span>162){
            int y=header/2+down(settings);
            button(g,span-97,y-16,88,32,hot==settings,false,down(settings));
            gear(g,float(span-81),float(y),hot==settings?ice:white);
            text(L"Settings",span-66,y,57,white,13);
        }
        g.Restore(headerTransform);
    }
    if(side){
        int w=std::max(railWidth,inset),z=height-header;
        g.TranslateTransform(0,REAL(header));
        g.SetClip(Rect(0,0,w,z));
        wallpaper(g,w,z,int(rows.size()));
        blendEdge(g,w,z,appId==1?Color(6,6,15):Color(8,8,17));
        // Carry the bottom of the app's header across the joint.
        line(g,appId==1?Color(22,24,39):Color(30,30,46),0,0,float(w),0);
        if(*heading())text(heading(),12,26,inset-61,white,21,1);
        int x=std::max(inset/2,inset-33),y=foldHeight()/2+down(fold),d=(pressed==divider?inset==railWidth:compact()||marketOpen())?1:-1;
        if(hot==fold)button(g,x-16,y-14,32,28,true,false,down(fold));
        for(int i:{-3,3}){
            line(g,ice,float(x+i-2*d),float(y-4),float(x+i+2*d),float(y),1.6f);
            line(g,ice,float(x+i+2*d),float(y),float(x+i-2*d),float(y+4),1.6f);
        }
        y=z-22-railGap()+down(pop);
        int margin=4+railGap()*6/10,half=16+railGap()*3/10;
        button(g,margin,y-half,w-2*margin,half*2,hot==pop,false,down(pop));
        auto popTransform=g.Save();
        g.TranslateTransform(REAL(std::min(w/2,33)-33),0);
        Color c=hot==pop?white:ice;
        line(g,c,29,float(y+3),39,float(y-7),1.7f);
        line(g,c,33,float(y-7),39,float(y-7),1.7f);
        line(g,c,39,float(y-7),39,float(y-1),1.7f);
        line(g,c,26,float(y-5),30,float(y-5),1.5f);
        line(g,c,26,float(y-5),26,float(y+7),1.5f);
        line(g,c,26,float(y+7),37,float(y+7),1.5f);
        line(g,c,37,float(y+7),37,float(y+3),1.5f);
        g.Restore(popTransform);
        if(w>=120)text(w>=193?L"Open in own window":L"Undock",51,y,w-62,white,13);
    }
    if(shared()){
        // Paint the moving item last. Neighbours slide into its old space
        // without changing live row identity until the pointer is released.
        const int picked=sorting()?pressed-entry:-1;
        const int count=int(rows.size()),step=side?rowStep():tabWidth();
        for(int pass=0;pass<count;++pass){
            int i=picked<0||pass<picked?pass:pass==count-1?picked:pass+1;
            bool lifted=i==picked;
            int shift=lifted?dragOffset:0;
            if(picked>=0&&!lifted){
                int distance=(abs(i-picked)-1)*step;
                if(i>picked)shift=-std::clamp(dragOffset-distance,0,step);
                else shift=std::clamp(-dragOffset-distance,0,step);
            }
            auto& row=rows[i];bool selected=showingSlot()?placeholder(row):row.root==root,over=picked<0&&hot==entry+i;
            int x=side?2+railGap()*7/10:66+i*tabWidth()+shift;
            int w=side?inset-2*x:tabWidth()-2,z=side?38+railGap()*8/10:41;
            int y=(side?rowCenter(i)-z/2+shift:7)+down(entry+i);
            if(w<23)continue;
            if(lifted){
                int cardHeight=side?z:37;
                glow(g,x+w/2,y+cardHeight/2,w/2+6,cardHeight/2+5,Color(90,40,208,255));
                fill(g,x,y,w,cardHeight,9,Color(39,67,96),Color(17,29,52),ice);
                spectrum(g,x+6,y+cardHeight-3,w-12,2,230);
                if(selected)fill(g,x,y+9,3,cardHeight-18,1,pink,pink);
            }else if(side){
                if(selected){
                    fill(g,x,y,w,z,10,Color(26,53,77),Color(15,34,54),Color(41,93,122));
                    glow(g,x+6,y+z/2,42,23,Color(65,99,75,191));
                    fill(g,x,y+10,inset<60?2:3,z-20,1,Color(255,90,182),pink);
                }else if(over)button(g,x,y,w,z,true,false,down(entry+i));
            }else if(selected){
                GraphicsPath p;
                p.AddBezier(x-6,48,x+2,48,x+3,46,x+3,39);
                p.AddLine(x+3,39,x+3,y+11);p.AddArc(x+3,y,22,22,180,90);
                p.AddArc(x+w-25,y,22,22,270,90);
                p.AddLine(x+w-3,y+11,x+w-3,39);p.AddBezier(x+w-3,39,x+w-3,46,x+w-2,48,x+w+6,48);
                LinearGradientBrush fillTab(Point(x,y),Point(x,48),Color(49,31,63),Color(16,16,35));
                g.FillPath(&fillTab,&p);Pen rim(Color(84,56,95));g.DrawPath(&rim,&p);
                spectrum(g,x+14,y,w-28,2,253);
                glow(g,x+35,y,55,26,Color(43,255,26,147));
            }else if(over)button(g,x+3,y,w-6,35,true,false,down(entry+i));
            int sz=std::min(w-8,side?28:24),mid=y+z/2,ix=x+(side?10:16);
            bool iconOnly=side?inset<120:w<105;
            if(iconOnly)ix=x+(w-sz)/2;
            if(row.icon){
                HDC dest=g.GetHDC();
                DrawIconEx(dest,px(ix),px(mid-sz/2+(side?header:0)),row.icon.get(),px(sz),px(sz),0,nullptr,DI_NORMAL);
                g.ReleaseHDC(dest);
            }
            const UINT stage=phase(row);
            const int arrowX=x+w-18;
            if(stage==staged){
                if(side){
                    auto at=arrowCenter(i);
                    readyArrow(g,at.x,at.y+shift+down(entry+i),iconOnly,picked<0&&hot==arrowPart(i),down(arrowPart(i)));
                }else if(iconOnly)readyArrow(g,ix+sz-4,mid+sz/2-4,true);
                else readyArrow(g,arrowX,mid);
            }else if(stage)drawDial(g,ix,mid-sz/2,sz,stage);
            if(!iconOnly){
                int tx=ix+sz+10;
                const int fullSpan=x+w-tx-8;
                int span=fullSpan;
                if(stage==staged)span=side?arrowX-16-tx:fullSpan-23;
                else if(over&&span>149){grip(g,x+w-18,mid,faint);span-=19;}
                // A left-row status changes only the ellipsis point, never the name or font.
                const int titleWidth=side?fullSpan:span;
                auto label=row.label;
                if(tray)if(auto title=tray->catalogTitle(row.id))label=title;
                if(titleWidth<137&&label==L"Critical Backgrounds")label=titleWidth>=86?L"Backgrounds":L"CB";
                if(titleWidth<82&&label==L"CriticalRGB")label=L"RGB";
                text(label,tx,mid,span,selected?(side?ice:white):over||side?white:soft,titleWidth>=144?14:13);
            }
        }
        if(picked>=0&&dropIndex>=0&&dropIndex<count&&dropIndex!=picked){
            int edgeIndex=dropIndex+(dropIndex>picked);
            if(side)spectrum(g,5,foldHeight()+edgeIndex*step-1,inset-10,2,255);
            else{
                float at=float(66+edgeIndex*step);
                line(g,ice,at,9,at,43,2);
            }
        }
    }
    if(side&&!marketOpen()){
        g.ResetClip();g.ResetTransform();g.ScaleTransform(scale,scale);
        bool resizing=hot==divider||pressed==divider;
        float x=float(inset)-1,mid=height*.5f;
        if(resizing)glow(g,inset-3,height/2,12,66,Color(58,105,229,255));
        line(g,resizing?ice:Color(98,105,145),x-3,mid-14,x-3,mid+14,resizing?3.f:2.f);
    }
    Graphics out(dc);
    out.SetCompositingMode(CompositingModeSourceCopy);
    out.DrawImage(&bitmap,0,0,r.right,r.bottom);
}
LRESULT CALLBACK Dock::child(HWND h,UINT m,WPARAM w,LPARAM l){
    if(m==WM_NCCREATE)SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
    auto self=(Dock*)GetWindowLongPtrW(h,GWLP_USERDATA);
    if(!self)return DefWindowProcW(h,m,w,l);
    auto& a=*self;
    POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
    auto id=[&]{return a.partAt(p);};
    switch(m){
    case WM_TIMER:
        if(w==catalogPoll&&a.tray)a.tray->receiveCatalog();
        if(w==animate)a.advance();
        if(w==ownerCheck&&a.floating.source&&!a.member(a.floating.source)){
            a.target(nullptr);a.endFloat(false);
        }
        if(w==dialTick&&!get(a.root,parked)&&!IsIconic(a.root)){
            // Restrict visible damage to the icon boxes. Stationary arrows
            // do not drive a timer or invalidate the host's content.
            for(int i=0;i<int(a.rows.size());++i){
                UINT stage=a.phase(a.rows[i]);
                if(!stage||stage==staged)continue;
                int x=a.tabs()?66+i*a.tabWidth():0;
                int y=a.tabs()?26:a.header+a.rowCenter(i);
                int span=a.tabs()?a.tabWidth():a.inset;
                RECT clip{a.px(x),a.px(y-17),a.px(x+span),a.px(y+18)};
                InvalidateRect(h,&clip,FALSE);
            }
        }
        if(w==health){
            if(a.tray)a.tray->requestCatalog();
            if(a.slot.id&&GetTickCount64()>=a.slot.until){a.releaseSlot();a.reconcile();return 0;}
            if(a.shared()&&!get(a.root,parked)&&!a.hasNavigation(a.root))a.transition(false);
            bool lost=a.pendingOwner!=nullptr;
            // The selected app can lose its controls after a successful
            // handoff without sending us another workspace notification.
            bool waiting=get(a.root,parked)!=0;
            for(auto& row:a.rows){
                if(a.placeholder(row)){
                    if(row.root&&!a.same(row.root))lost=true;
                    continue;
                }
                if(!a.same(row.root))lost=true;
                else{
                    if(!row.icon){a.loadIcon(row);if(row.icon)a.repaint();}
                    if(waiting&&row.root!=a.root&&a.hasNavigation(row.root))waiting=false;
                }
            }
            lost=lost||waiting;
            if(lost)a.reconcile();
        }
        return 0;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{PAINTSTRUCT ps{};auto dc=BeginPaint(h,&ps);a.paint(h,dc);EndPaint(h,&ps);return 0;}
    case WM_SETCURSOR:{
        if(a.hiddenTest)return TRUE;
        POINT cursor{};
        bool resize=a.pressed==divider||(!a.pressed&&GetCursorPos(&cursor)&&ScreenToClient(h,&cursor)&&a.partAt(cursor)==divider);
        SetCursor(LoadCursorW(nullptr,resize?IDC_SIZEWE:a.moving?IDC_SIZEALL:IDC_HAND));return TRUE;}
    case WM_NCHITTEST:
        ScreenToClient(h,&p);
        if(a.frameHit(p))return HTTRANSPARENT;
        return id()||(a.shared()&&!a.tabs()&&p.y>=a.px(a.header))?HTCLIENT:HTTRANSPARENT;
    case WM_PRINTCLIENT:if(w)a.paint(h,HDC(w));return 0;
    case WM_RBUTTONUP:if(id()==handle&&a.shared()&&!a.hiddenTest)a.menu(true);return 0;
    case WM_LBUTTONDOWN:{
        const int part=id();ClientToScreen(h,&p);
        if(a.beginPress(part,p)){
            if(a.hiddenTest)return 0;
            // Forward the original press before taking focus or capture.
            // WM_MOVING supplies the same opacity and guides as any caption.
            SendMessageW(a.root,WM_NCLBUTTONDOWN,HTCAPTION,MAKELPARAM(p.x,p.y));
            // The nested native move loop can also close the host.
            if(GetWindowLongPtrW(h,GWLP_USERDATA)!=(LONG_PTR)self)return 0;
            bool open=a.handleClick;
            a.handleClick=false;a.hot=0;a.repaint();
            if(open)a.click(handle);
            return 0;
        }
        SetFocus(h);SetCapture(h);return 0;}
    case WM_MOUSEMOVE:{
        int next=a.pressed==divider?divider:id();
        if(a.hot!=next){a.hot=next;a.repaint();}
        TRACKMOUSEEVENT t{sizeof t,TME_LEAVE,h,0};TrackMouseEvent(&t);
        if(a.pressed){ClientToScreen(h,&p);a.track(p,nullptr);}
        return 0;}
    case WM_MOUSELEAVE:a.hot=0;a.repaint();return 0;
    case WM_LBUTTONUP:{
        auto up=id();ClientToScreen(h,&p);
        if(a.moving||a.pressed>=entry)a.track(p,nullptr);
        a.finish(false,p,up);return 0;}
    case WM_KEYDOWN:if(w!=VK_ESCAPE)break;
        if(a.tray&&a.tray->open&&!a.pressed)a.tray->toggle();
        [[fallthrough]];
    case WM_CANCELMODE:case WM_CAPTURECHANGED:if(a.pressed)a.finish(true);return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
LRESULT CALLBACK Dock::parent(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data){
    auto& a=*(Dock*)data;
    if(m==WM_WINDOWPOSCHANGING&&l&&a.floating.source){
        // A host's deferred monitor/DPI fit may run between two tear moves.
        // Allow its size change, but the pointer still owns the origin.
        auto pos=reinterpret_cast<WINDOWPOS*>(l);
        if(!(pos->flags&SWP_NOMOVE)){
            pos->x=a.floating.pointer.x-a.floating.offset.x;
            pos->y=a.floating.pointer.y-a.floating.offset.y;
        }
    }
    if(m==tearBegin||m==tearMove||m==tearDrop||m==tearCancel){
        auto from=(HWND)w;
        if(!a.ready||a.removed||from==h||!a.member(from))return 0;
        auto point=unpackPoint(l);
        if(m==tearBegin){
            if(a.same(from)&&get(from,tearing)==(UINT_PTR)h&&get(h,parked))a.startFloat(from,point);
        }else if(a.floating.source==from){
            if(m!=tearCancel)a.follow(point);
            if(m==tearDrop||m==tearCancel)a.endFloat(m==tearCancel);
        }
        return 0;
    }
    if(m==offerClick){a.receiveClick((HWND)w,ULONG_PTR(l));return 0;}
    if(m==confirmClick)return a.consumeClick({(HWND)w,ULONG_PTR(l)})?1:0;
    if(m==reserveSlot){
        auto sender=(HWND)w;
        if(!a.removed&&!a.restoring&&sender!=h&&a.same(sender)&&get(sender,updating)==restarting)
            a.reserve(sender);
        return 0;
    }
    if(m==changed){
        if(w==4){
            if(a.pressed>=entry&&!a.detach)a.finish(true);
            a.refreshOrder();return 0;
        }
        if(w==3){
            a.refreshDial();
            if(a.marketOpen())InvalidateRect(a.tray->panel,nullptr,FALSE);
            return 0;
        }
        if(w==2){a.restore();return 0;}
        if(w==1){a.frontHandle();if(a.covered())a.updateSurface();}
        else a.reconcile();
        return 0;
    }
    if(m==WM_NCHITTEST&&a.ready){
        POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};ScreenToClient(h,&p);
        if(int frame=a.frameHit(p))return frame;
        if(p.y>=a.px(5)&&p.y<a.body.top&&p.x>a.px(5)&&p.x<a.body.right-a.px(5))
            return a.hit(false,int(p.x/a.scale),0)?HTCLIENT:HTCAPTION;
    }
    if(m==WM_PARENTNOTIFY&&LOWORD(w)==WM_CREATE&&a.ready)PostMessageW(h,changed,1,0);
    if((m==WM_KEYDOWN||m==WM_CHAR||m==WM_MOUSEWHEEL)&&a.covered())return 0;
    if(!a.hiddenTest&&a.ready&&!a.removed){
        if(m==WM_ENTERSIZEMOVE)a.beforeMove=box(h);
        if(m==WM_MOVING){
            POINT p{};if(GetCursorPos(&p))a.captionMove(p,a.destination(p));
        }
        if(m==WM_CANCELMODE){
            if(a.pressed)a.finish(true);
            a.handleClick=false;
            if(a.caption)a.finish(true);
        }
        if(m==WM_EXITSIZEMOVE&&a.caption){
            POINT p{};auto now=box(h);
            bool cancel=EqualRect(&now,&a.beforeMove)||!GetCursorPos(&p);
            if(!cancel&&!a.shared())a.track(p,a.destination(p));
            a.finish(cancel,p);
        }
    }
    if(m==WM_SIZE&&w!=SIZE_MINIMIZED)a.size();
    if(m==WM_WINDOWPOSCHANGED&&a.ready&&!a.removed&&l&&
       (reinterpret_cast<WINDOWPOS*>(l)->flags&SWP_SHOWWINDOW)){
        a.frontHandle();a.repaint();
    }
    if(m==WM_EXITSIZEMOVE||m==WM_QUERYENDSESSION)a.remember();
    if(m==WM_SHOWWINDOW&&!a.changing){
        if(!w&&!get(h,parked)&&!a.restoring){
            a.handleClick=false;
            if(a.caption||a.pressed)a.finish(true);
            if(a.floating.source)a.endFloat(false);
            a.remember();a.notify();put(h,mark,0);a.restoring=true;
            KillTimer(a.bar,health);
        }
        else if(w&&a.restoring)PostMessageW(h,changed,2,0);
        else if(w&&get(h,parked)){
            for(auto& row:a.rows)if(a.same(row.root)&&!get(row.root,parked)){a.take(row.root);break;}
        }
    }
    if(m==WM_DESTROY)a.remove();
    if(m==WM_NCDESTROY){
        RemoveWindowSubclass(h,parent,1);delete &a;
    }
    return DefSubclassProc(h,m,w,l);
}
bool Dock::attach(HWND win,DWORD id,UINT_PTR test){
    root=win;hiddenTest=test!=0;domain=test?test:1;
    appId=id;store=layoutPath(hiddenTest,domain);readOrder();
    GdiplusStartupInput input;
    if(GdiplusStartup(&token,&input,nullptr)!=Ok)return false;
    WNDCLASSW c{};c.lpfnWndProc=child;c.hInstance=GetModuleHandleW(nullptr);
    c.lpszClassName=L"CEC.Dock.Controls.1";c.hCursor=LoadCursorW(nullptr,IDC_HAND);
    if(!RegisterClassW(&c)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return false;
    faces=std::make_unique<Faces>(id);
    auto make=[&](DWORD style){return CreateWindowExW(0,c.lpszClassName,L"",WS_CHILD|style,0,0,1,1,
        win,nullptr,c.hInstance,this);};
    bar=make(WS_VISIBLE|WS_CLIPSIBLINGS);
    if(!bar||!SetWindowSubclass(win,parent,1,(DWORD_PTR)this))return false;
    ownIcon=readIcon(root);
    if(ownIcon)put(root,brand,(ULONG_PTR)ownIcon.get());
    put(root,identity,id);put(root,group,fresh());ready=true;restoring=true;
    collect(false);
    if(!prepareResume()){
        if(hiddenTest)restore();else PostMessageW(root,changed,2,0);
    }
    return true;
}
void Dock::remove(){
    if(removed)return;
    remember();
    removed=true;
    tray.reset();
    auto old=peers();
    if(pressed||caption)finish(true);
    if(floating.source)endFloat(true);
    restoreOpacity();
    put(root,tearing,0);
    put(root,offerKey,0);
    clearGroup();put(root,mark,0);put(root,identity,0);put(root,brand,0);
    for(HWND h:old)if(h!=root&&member(h))PostMessageW(h,changed,0,0);
    if(IsWindow(cover))DestroyWindow(cover);
    if(IsWindow(bar))DestroyWindow(bar);
    faces.reset();
    if(token)GdiplusShutdown(token);
}
}
extern "C" __declspec(dllexport) BOOL WINAPI CecDockAttach(HWND root,DWORD appId){
    DWORD_PTR value=0;
    if(GetWindowSubclass(root,cec::Dock::parent,1,&value))return TRUE;
    auto d=std::make_unique<cec::Dock>();
    if(!d->attach(root,appId)){d->remove();return FALSE;}
    d.release();return TRUE;
}
extern "C" __declspec(dllexport) BOOL WINAPI CecDockArea(HWND root,RECT* out){
    DWORD_PTR value=0;
    if(!out||!GetWindowSubclass(root,cec::Dock::parent,1,&value))return FALSE;
    auto d=(cec::Dock*)value;
    d->frontHandle();
    *out=d->body;
    return TRUE;
}


// Only the owning app can bind its existing update action.
static cec::Dock* attachedDock(HWND root){
    DWORD_PTR value=0;
    return GetWindowSubclass(root,cec::Dock::parent,1,&value)?(cec::Dock*)value:nullptr;
}
extern "C" __declspec(dllexport) void WINAPI CecDockUpdate(HWND root,UINT stage){
    if(auto d=attachedDock(root))d->updateStage(stage);
}
extern "C" __declspec(dllexport) void WINAPI CecDockBindOffer(HWND root,cec::OfferHandler handler){
    if(auto d=attachedDock(root)){
        d->onOffer=handler;
        cec::put(root,cec::offerKey,handler&&cec::get(root,cec::updating)==cec::staged?cec::fresh():0);
    }
}
extern "C" __declspec(dllexport) BOOL WINAPI CecDockResuming(HWND root){
    auto d=attachedDock(root);return d&&d->resumeOwner;
}
extern "C" __declspec(dllexport) void WINAPI CecDockReady(HWND root){
    if(auto d=attachedDock(root))d->resumeReady();
}

#if __has_include("CECMarketplace.h")
#include "CECMarketplace.h"
#endif
