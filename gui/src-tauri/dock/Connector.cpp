// Link this object into a native host or expose it through CECDock.dll for P/Invoke.
// The workspace is optional. No registry lookup, DLL search or process startup.
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <strsafe.h>
#include "WorkspacePin.h"
#pragma comment(lib,"bcrypt.lib")

namespace {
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
    struct Pin { LPCWSTR path; const char* hash; };
    constexpr Pin pins[]={{WORKSPACE_PATH,WORKSPACE_HASH},
                          {PREVIOUS_WORKSPACE_PATH,PREVIOUS_WORKSPACE_HASH}};
    for(const auto& pin:pins){
        if(FAILED(StringCchCopyW(path+n+1,32768-n-1,pin.path)))return nullptr;
        HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                                FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
        if(file==INVALID_HANDLE_VALUE){
            const auto error=GetLastError();
            if(error==ERROR_PATH_NOT_FOUND||error==ERROR_FILE_NOT_FOUND)continue;
            return nullptr;
        }
        // A present image must match its own pin. Never downgrade on a mismatch.
        HMODULE image=matches(file,pin.hash)?LoadLibraryExW(path,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32):nullptr;
        CloseHandle(file);
        return image;
    }
    return nullptr;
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
