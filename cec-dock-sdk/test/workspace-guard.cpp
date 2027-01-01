// No registry writes, HWNDs or app startup. Exercise the real loader with an
// in-memory view of the per-user MSI component registrations.
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#include <cstdio>
#include <cwchar>
#include "WorkspacePin.h"
namespace {
DWORD other=1;
wchar_t proof[206]{},extra[206]{};
constexpr wchar_t peer[]=L"Dock-aaaaaaaaaaaaaaaaaaaaaaaa";
HRESULT localPath(REFKNOWNFOLDERID,DWORD,HANDLE,PWSTR* path){
    *path=static_cast<PWSTR>(CoTaskMemAlloc(32768*sizeof(wchar_t)));
    return *path && GetFullPathNameW(L"..",32768,*path,nullptr)?S_OK:E_FAIL;
}
LSTATUS openKey(HKEY,LPCWSTR,DWORD,REGSAM,HKEY* key){*key=HKEY_CURRENT_USER;return ERROR_SUCCESS;}
LSTATUS enumerate(HKEY,DWORD i,LPWSTR name,LPDWORD n,LPDWORD,LPDWORD type,LPBYTE data,LPDWORD size){
    if(i>=3)return ERROR_NO_MORE_ITEMS;
    wchar_t component[30]{};
    const wchar_t* record=i==0?proof:i==1?extra:nullptr;
    if(record&&*record){
        swprintf_s(component,L"Dock-%.24s",record+12);
        wcscpy_s(name,*n,component);
        *type=REG_SZ;
        *size=206*sizeof(wchar_t);
        memcpy(data,record,*size);
    }else{
        wcscpy_s(name,*n,i==0?WORKSPACE_COMPONENT:i==1?peer:L"Updates-bbbbbbbbbbbbbbbbbbbbbbbb");
        *type=REG_DWORD;
        *size=sizeof(DWORD);
        const DWORD value=i==0?1:i==1?other:9999;
        memcpy(data,&value,sizeof(value));
    }
    *n=DWORD(wcslen(name));
    return ERROR_SUCCESS;
}
LSTATUS closeKey(HKEY){return ERROR_SUCCESS;}
}
#define SHGetKnownFolderPath localPath
#define RegOpenKeyExW openKey
#define RegEnumValueW enumerate
#define RegCloseKey closeKey
#include "../Connector.cpp"
#undef SHGetKnownFolderPath
#undef RegOpenKeyExW
#undef RegEnumValueW
#undef RegCloseKey
int wmain(int argc,wchar_t** argv){
        if(argc<3||wcslen(argv[2])!=205)return 10;
    wcscpy_s(proof,argv[2]);
    if(argc>3)wcscpy_s(extra,argv[3]);
    auto is=[&](const wchar_t* mode){return !wcscmp(argv[1],mode);};
    if(is(L"tamper"))proof[204]=proof[204]==L'a'?L'b':L'a';
    if(is(L"hold-other")){
        wchar_t root[32768]{};
        Candidates otherList;
        memset(otherList.entries[0].sha,'a',64);
        Revision chosen{};
        if(!GetFullPathNameW(L"..",32768,root,nullptr) ||!claim(root,otherList,chosen))return 11;
    }else{
        if(is(L"newer"))other=WORKSPACE_GENERATION+1;
        if(is(L"conflict"))other=WORKSPACE_GENERATION;
        const bool legacy=is(L"legacy-companions");
        const bool expect=is(L"hold")||is(L"current")||legacy;
        const int height=CecDockFooterHeightAtDpi(96);
        const bool loaded=GetModuleHandleW(L"CECWorkspace.dll")!=nullptr;
        if(height!=(expect?38:0)||loaded!=expect)return 12;
        if(legacy){
            // The earlier workspace holds the session. Its ordinary APIs
            // remain usable while both optional entry points are absent.
            auto image=GetModuleHandleW(L"CECWorkspace.dll");
            if(GetProcAddress(image,"CecMarketplaceInGroup")||
               GetProcAddress(image,"CecMarketplaceOpenInstalled")||
               CecMarketplaceInGroup(nullptr,5)!=-1||
               CecMarketplaceOpenInstalled(nullptr,5))return 16;
        }
        if(expect){
            wchar_t path[32768]{},component[40]{};
            const wchar_t* selected=argc>4?argv[4]:proof;
            swprintf_s(component,L"\\Dock-%.24s\\",selected+12);
            if(!GetModuleFileNameW(GetModuleHandleW(L"CECWorkspace.dll"),path,32768)||!wcsstr(path,component))return 15;
        }
        if(!is(L"hold"))return 0;
    }
    HANDLE event=CreateFileW(L"mapped",GENERIC_WRITE,0,nullptr,CREATE_NEW,0,nullptr);
    if(event==INVALID_HANDLE_VALUE)return 13;
    CloseHandle(event);
    for(int i=0;i<600;++i){
        if(GetFileAttributesW(L"finish")!=INVALID_FILE_ATTRIBUTES)return 0;
        Sleep(25);
    }
    return 14;
}

