// Link this object into a native host or expose it through CECDock.dll for P/Invoke.
// Own pin or signed same-ABI installed release, one verified digest per session.
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <strsafe.h>
#include <shlobj.h>
#include "WorkspacePin.h"
#pragma comment(lib,"bcrypt.lib")
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")

namespace {
struct Revision { DWORD generation; char sha[65]; };
extern "C" __declspec(dllexport) const wchar_t CecWorkspacePin[]=WORKSPACE_COMPONENT;
constexpr Revision own={WORKSPACE_GENERATION,WORKSPACE_HASH};
constexpr DWORD minimumCompatible=2;
bool unhex(const wchar_t* s,BYTE* data,size_t n){
    for(size_t i=0;i<n*2;i++){
        wchar_t c=s[i];
        int x=c>=L'0'&&c<=L'9'?c-L'0':c>=L'a'&&c<=L'f'?c-L'a'+10:-1;
        if(x<0)return false;
        if(i%2)data[i/2]|=BYTE(x);else data[i/2]=BYTE(x<<4);
    }
    return true;
}
// Check the same ABI-bound, canonical signed record as the MSI packager.
// No registry text becomes a path. Only a validated digest may select an image.
bool receipt(const wchar_t* text,Revision& r){
    if(wcslen(text)!=205||wcsncmp(text,L"v1.",3)||text[11]!=L'.'||text[76]!=L'.')return false;
    BYTE rank[4],digest[32],sig[64];
    if(!unhex(text+3,rank,4)||!unhex(text+12,digest,32)||!unhex(text+77,sig,64))return false;
    r={};
    for(auto x:rank)r.generation=(r.generation<<8)|x;
    if(r.generation<minimumCompatible||r.generation>0x7fffffff)return false;
    for(int i=0;i<64;i++)r.sha[i]=char(text[12+i]);
    char msg[208];
    if(FAILED(StringCchPrintfA(msg,ARRAYSIZE(msg),
       "{\"format\":\"cec-updates-v1\",\"kind\":\"workspace\",\"abi\":1,\"generation\":%lu,\"sha256\":\"%s\"}",r.generation,r.sha)))return false;
    struct { BCRYPT_ECCKEY_BLOB hdr; BYTE xy[64]; } blob={{BCRYPT_ECDSA_PUBLIC_P256_MAGIC,32},{}};
    if(!unhex(L"5508270b56303cc774349c0350ba9c03668481f90fb9aab1f177168cdf8e7e89bd411003af6b8db098ed9dc9098086b49a51513e34f515f6a789156e1558d663",blob.xy,64))return false;
    BCRYPT_ALG_HANDLE sha=nullptr,ec=nullptr;
    BCRYPT_KEY_HANDLE pub=nullptr;
    BYTE hashed[32];
    bool ok=BCryptOpenAlgorithmProvider(&sha,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0 &&
        BCryptHash(sha,nullptr,0,reinterpret_cast<BYTE*>(msg),ULONG(strlen(msg)),hashed,sizeof hashed)>=0 &&
        BCryptOpenAlgorithmProvider(&ec,BCRYPT_ECDSA_P256_ALGORITHM,nullptr,0)>=0 &&
        BCryptImportKeyPair(ec,nullptr,BCRYPT_ECCPUBLIC_BLOB,&pub,reinterpret_cast<BYTE*>(&blob),sizeof blob,0)>=0 &&
        BCryptVerifySignature(pub,nullptr,hashed,sizeof hashed,sig,sizeof sig,0)>=0;
    if(pub)BCryptDestroyKey(pub);
    if(ec)BCryptCloseAlgorithmProvider(ec,0);
    if(sha)BCryptCloseAlgorithmProvider(sha,0);
    return ok;
}
struct Candidates {
    Revision entries[32]{own};
    size_t count=1,best=0;
    bool add(const wchar_t* name,const wchar_t* data){
        Revision item{};
        if(!receipt(data,item))return false;
        for(int i=0;i<24;i++)if(name[i+5]!=item.sha[i])return false;
        for(size_t i=0;i<count;i++){
            if(entries[i].generation==item.generation)return !strcmp(entries[i].sha,item.sha);
            if(!strcmp(entries[i].sha,item.sha))return false;
        }
        if(count>=ARRAYSIZE(entries))return false;
        if(entries[best].generation<item.generation)best=count;
        entries[count++]=item;
        return true;
    }
    const Revision* find(const char* digest)const{
        for(size_t i=0;i<count;i++)if(!memcmp(digest,entries[i].sha,64))return &entries[i];
        return nullptr;
    }
};
bool inventory(const wchar_t* root,Candidates& list){
    PWSTR local=nullptr;
    if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,KF_FLAG_DONT_VERIFY,nullptr,&local)))return false;
    const bool installed=!_wcsicmp(local,root);
    CoTaskMemFree(local);
    if(!installed)return true;
    HKEY key=nullptr;
    LSTATUS result=RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\Critical Error Computing\\Shared",
                                 0,KEY_QUERY_VALUE|KEY_WOW64_64KEY,&key);
    if(result==ERROR_FILE_NOT_FOUND)return true;
    if(result!=ERROR_SUCCESS)return false;
    bool ok=false;
    for(DWORD i=0;i<4096;++i){
        wchar_t name[256]{},data[256]{};
        DWORD size=sizeof(data),chars=ARRAYSIZE(name),type=0;
        result=RegEnumValueW(key,i,name,&chars,nullptr,&type,reinterpret_cast<BYTE*>(data),&size);
        if(result==ERROR_NO_MORE_ITEMS){ok=true;break;}
        if(result!=ERROR_SUCCESS)break;
        if(chars!=29||_wcsnicmp(name,L"Dock-",5)||wcsspn(name+5,L"0123456789abcdefABCDEF")!=24)continue;
        if(type==REG_DWORD && size==sizeof(DWORD)&&data[0]==1&&!data[1])continue;
        if(type!=REG_SZ||size!=206*sizeof(wchar_t)||data[205]||!list.add(name,data))break;
    }
    RegCloseKey(key);
    return ok;
}
// One digest per installation root and interactive session. The last process
// exit destroys the lease, including after a crash. No shared pointers or paths.
HANDLE claim(const wchar_t* root,const Candidates& list,Revision& selected){
    HANDLE dir=CreateFileW(root,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                          nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if(dir==INVALID_HANDLE_VALUE)return nullptr;
    BY_HANDLE_FILE_INFORMATION info{};
    BOOL read=GetFileInformationByHandle(dir,&info);
    CloseHandle(dir);
    if(!read)return nullptr;
    wchar_t name[128]{};
    if(FAILED(StringCchPrintfW(name,ARRAYSIZE(name),L"Local\\CEC.Workspace.1.Image.Signed.%08lx.%08lx.%08lx",
                              info.dwVolumeSerialNumber,info.nFileIndexHigh,info.nFileIndexLow)))return nullptr;
    wchar_t gate[144]{};
    if(FAILED(StringCchPrintfW(gate,ARRAYSIZE(gate),L"%s.Gate",name)))return nullptr;
    HANDLE mutex=CreateMutexW(nullptr,FALSE,gate);
    if(!mutex)return nullptr;
    HANDLE lease=nullptr;
    const DWORD wait=WaitForSingleObject(mutex,250);
    if(wait==WAIT_OBJECT_0 || wait==WAIT_ABANDONED){
        lease=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,64,name);
        if(lease){
            const bool existing=GetLastError()==ERROR_ALREADY_EXISTS;
            auto view=static_cast<char*>(MapViewOfFile(lease,FILE_MAP_WRITE,0,0,64));
            if(view&&!existing)CopyMemory(view,list.entries[list.best].sha,64);
            const Revision* ok=view?list.find(view):nullptr;
            if(ok)selected=*ok;
            if(view)UnmapViewOfFile(view);
            if(!ok){CloseHandle(lease);lease=nullptr;}
        }
        ReleaseMutex(mutex);
    }
    CloseHandle(mutex);
    return lease;
}
bool matches(HANDLE file,const char* expected){
    LARGE_INTEGER size{};
    if(!GetFileSizeEx(file,&size)||size.QuadPart<=0||size.QuadPart>8388608)return false;
    BCRYPT_ALG_HANDLE alg=nullptr;
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return false;
    BCRYPT_HASH_HANDLE hash=nullptr;
    bool ok=BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0)>=0;
    BYTE buf[8192],digest[32]{};
    while(ok){
        DWORD n=0;
        ok=ReadFile(file,buf,sizeof buf,&n,nullptr)!=FALSE;
        if(!ok||!n)break;
        ok=BCryptHashData(hash,buf,n,0)>=0;
    }
    ok=ok&&BCryptFinishHash(hash,digest,sizeof digest,0)>=0;
    if(hash)BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg,0);
    constexpr char digits[]="0123456789abcdef";
    for(int i=0;ok&&i<32;++i)
        ok=digits[digest[i]>>4]==expected[2*i]&&digits[digest[i]&15]==expected[2*i+1];
    return ok;
}
HMODULE load(){
    wchar_t path[32768];
    DWORD n=GetModuleFileNameW(nullptr,path,32768);
    if(!n||n>=32768)return nullptr;
    for(int i=0;i<2;++i){
        while(n&&path[n-1]!=L'\\')--n;
        if(!n)return nullptr;
        --n;
    }
    path[n]=0;
    Candidates list;
    if(!inventory(path,list))return nullptr;
    Revision selected{};
    HANDLE lease=claim(path,list,selected);
    if(!lease)return nullptr;
    wchar_t component[30]=L"Dock-";
    for(int i=0;i<24;++i)component[i+5]=wchar_t(selected.sha[i]);
    if(FAILED(StringCchPrintfW(path+n,32768-n,L"\\CEC Shared\\%s\\CECWorkspace.dll",component))){
        CloseHandle(lease);return nullptr;
    }
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    if(file==INVALID_HANDLE_VALUE){CloseHandle(lease);return nullptr;}
    FILE_ATTRIBUTE_TAG_INFO attr{};
    bool valid=GetFileInformationByHandleEx(file,FileAttributeTagInfo,&attr,sizeof attr)&&
               !(attr.FileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)&&matches(file,selected.sha);
    HMODULE image=valid?LoadLibraryExW(path,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32):nullptr;
    // Keep the successful lease, like the image itself, until process exit.
    if(!image&&lease)CloseHandle(lease);
    CloseHandle(file);
    return image; // Window subclasses and callbacks live for the host's lifetime.
}
HMODULE workspace(){static const auto image=load();return image;}
template<class T> T resolve(const char* name){
    static_assert(sizeof(T)==sizeof(FARPROC));
    const auto image=workspace();
    FARPROC proc=image?GetProcAddress(image,name):nullptr;
    T typed;
    CopyMemory(&typed,&proc,sizeof typed);
    return typed;
}
}
using Offer=void(WINAPI*)(HWND);
#define FORWARD(type,name,args,call,missing) \
    extern "C" __declspec(dllexport) type WINAPI name args { \
        static const auto fn=resolve<decltype(&name)>(#name); \
        if(fn)return fn call; \
        return missing; \
    }
FORWARD(BOOL,CecDockAttach,(HWND h,DWORD id),(h,id),FALSE)
FORWARD(BOOL,CecMarketplaceAttach,(HWND h),(h),FALSE)
FORWARD(BOOL,CecDockArea,(HWND h,RECT* r),(h,r),FALSE)
FORWARD(BOOL,CecDockResuming,(HWND h),(h),FALSE)
FORWARD(void,CecDockReady,(HWND h),(h),void())
FORWARD(void,CecDockUpdate,(HWND h,UINT stage),(h,stage),void())
FORWARD(void,CecDockBindOffer,(HWND h,Offer callback),(h,callback),void())
FORWARD(int,CecDockHeaderHeight,(int w,int h),(w,h),0)
FORWARD(int,CecDockHeaderHeightAtDpi,(int w,int h,UINT dpi),(w,h,dpi),0)
FORWARD(int,CecDockFooterHeightAtDpi,(UINT dpi),(dpi),0)
FORWARD(BOOL,CecMarketplaceOpenInstalled,(HWND h,DWORD id),(h,id),FALSE)
FORWARD(int,CecMarketplaceInGroup,(HWND h,DWORD id),(h,id),-1)
