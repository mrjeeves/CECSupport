#pragma once
// Catalog entries are display data only. Nothing here can identify a program
// to run, an installer, an update source or a path on the local machine.
#include <winhttp.h>
#include <roapi.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <filesystem>
#include <atomic>
#include <vector>
#include <memory>
#include <algorithm>
#pragma comment(lib,"winhttp.lib")
#pragma comment(lib,"windowsapp.lib")

namespace cec::catalog {
namespace fs=std::filesystem;
constexpr wchar_t host[]=L"www.criticalerrorcomputing.com";
constexpr wchar_t route[]=L"/pages/downloads?view=cec-apps-v1";
constexpr int capacity=24;
constexpr DWORD limit=16384;
constexpr ULONGLONG hour=3600000;
struct Entry { std::wstring key,title,page,about; };
using List=std::vector<Entry>;
inline bool slug(const std::wstring& s){
    return !s.empty()&&s.front()!=L'-'&&s.back()!=L'-'&&s.find(L"--")==s.npos&&
        s.find_first_not_of(L"abcdefghijklmnopqrstuvwxyz0123456789-")==s.npos;
}
inline bool clean(const std::wstring& s,size_t n){
    if(s.empty()||s.size()>n||iswspace(s.front())||iswspace(s.back()))return false;
    for(auto c:s)if(c<32||(c>=127&&c<161)||c==L'<'||c==L'>'||c==0xad||c==0x61c||
        (c>=0x200b&&c<=0x200f)||(c>=0x2028&&c<=0x202e)||(c>=0x2060&&c<=0x206f)||c==0xfeff)return false;
    return true;
}
inline List parse(const std::string& raw)try{
    using namespace winrt::Windows::Data::Json;
    if(raw.empty()||raw.size()>limit||!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,raw.data(),int(raw.size()),nullptr,0))return {};
    auto doc=JsonObject::Parse(winrt::to_hstring(raw));
    if(doc.Size()!=2||doc.GetNamedString(L"schema")!=L"cec-apps-v1")return {};
    auto apps=doc.GetNamedArray(L"apps");
    if(!apps.Size()||apps.Size()>capacity)return {};
    List result;
    for(unsigned i=0;i<apps.Size();++i){
        auto a=apps.GetObjectAt(i);
        if(a.Size()!=4)return {};
        auto value=[&](LPCWSTR name){auto text=a.GetNamedString(name);return std::wstring(text.data(),text.size());};
        Entry e{value(L"key"),value(L"title"),value(L"page"),value(L"about")};
        if(e.key.size()>32||!slug(e.key)||e.page.size()>60||!slug(e.page)||
           !clean(e.title,48)||!clean(e.about,130))return {};
        for(auto& other:result)if(other.key==e.key||other.page==e.page)return {};
        result.push_back(std::move(e));
    }
    return result;
}catch(...){return {};}
struct Internet {
    HINTERNET h;
    ~Internet(){if(h)WinHttpCloseHandle(h);}
};
inline std::string fetch(){
    Internet session{WinHttpOpen(L"CEC-AppCatalog/1",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0)};
    if(!session.h||!WinHttpSetTimeouts(session.h,3500,3500,3500,5000))return {};
    Internet origin{WinHttpConnect(session.h,host,INTERNET_DEFAULT_HTTPS_PORT,0)};
    if(!origin.h)return {};
    Internet req{WinHttpOpenRequest(origin.h,L"GET",route,nullptr,nullptr,nullptr,WINHTTP_FLAG_SECURE)};
    DWORD disabled=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;
    if(!req.h||!WinHttpSetOption(req.h,WINHTTP_OPTION_DISABLE_FEATURE,&disabled,sizeof(disabled))||
       !WinHttpSendRequest(req.h,nullptr,0,nullptr,0,0,0)||!WinHttpReceiveResponse(req.h,nullptr))return {};
    DWORD status=0,sz=sizeof(status);
    if(!WinHttpQueryHeaders(req.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
        nullptr,&status,&sz,nullptr)||status!=200)return {};
    std::string content;
    auto end=GetTickCount64()+10000;
    while(GetTickCount64()<end){
        char bytes[2048];DWORD n=0;
        if(!WinHttpReadData(req.h,bytes,sizeof(bytes),&n)||content.size()+n>limit)return {};
        if(!n)return content;
        content.append(bytes,n);
    }
    return {};
}
inline ULONGLONG now(){
    FILETIME f{};GetSystemTimeAsFileTime(&f);
    return (ULONGLONG(f.dwHighDateTime)<<32)|f.dwLowDateTime;
}
inline std::string read(const fs::path& path,ULONGLONG& age){
    HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
                          FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(f==INVALID_HANDLE_VALUE)return {};
    BY_HANDLE_FILE_INFORMATION info{};
    char buffer[limit];DWORD size=0;
    bool ok=GetFileInformationByHandle(f,&info)&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)&&
        !info.nFileSizeHigh&&info.nFileSizeLow<=limit&&ReadFile(f,buffer,limit,&size,nullptr)&&size==info.nFileSizeLow;
    CloseHandle(f);
    if(!ok)return {};
    age=(now()-((ULONGLONG(info.ftLastWriteTime.dwHighDateTime)<<32)|info.ftLastWriteTime.dwLowDateTime))/10000;
    return std::string(buffer,size);
}
inline void save(const fs::path& path,const std::string& raw){
    std::error_code ec;
    fs::create_directories(path.parent_path(),ec);
    if(ec)return;
    auto temp=path.wstring()+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
    HANDLE f=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f==INVALID_HANDLE_VALUE)return;
    DWORD n=0;
    bool ok=WriteFile(f,raw.data(),DWORD(raw.size()),&n,nullptr)&&n==raw.size();
    CloseHandle(f);
    if(!ok||!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING))DeleteFileW(temp.c_str());
}
// Only the worker uses WinRT and WinHTTP. The host can exit during a fetch.
// There are no HWNDs, dock pointers or UI callbacks on the worker.
struct Job {
    fs::path file;
    List cached,online;
    ULONGLONG retry=5*60000;
    std::atomic<bool> loaded{false},done{false};
    HMODULE module=nullptr;
    template<class Fetch> void run(Fetch get){
        ULONGLONG age=0;
        cached=parse(read(file,age));
        loaded=true;
        if(!cached.empty()&&age<hour){retry=hour-age;return;}
        // Serialize only stale refreshes. A crash releases the lease automatically.
        // Never block a UI thread or keep an owner alive between requests.
        std::error_code ec;
        fs::create_directories(file.parent_path(),ec);
        struct Lease {
            HANDLE h;
            ~Lease(){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);}
        } lease{CreateFileW((file.wstring()+L".refresh").c_str(),GENERIC_WRITE|DELETE,
                            0,nullptr,OPEN_ALWAYS,FILE_FLAG_DELETE_ON_CLOSE,nullptr)};
        if(lease.h==INVALID_HANDLE_VALUE&&GetLastError()==ERROR_SHARING_VIOLATION){
            retry=10000;return;
        }
        // Another host might have finished between our read and lease acquisition.
        online=parse(read(file,age));
        if(!online.empty()&&age<hour){retry=hour-age;return;}
        auto raw=get();
        online=parse(raw);
        if(!online.empty()){save(file,raw);retry=hour;}
    }
};
inline DWORD WINAPI worker(void* data){
    HMODULE mod=nullptr;
    {
        std::unique_ptr<std::shared_ptr<Job>> arg(static_cast<std::shared_ptr<Job>*>(data));
        auto& job=**arg;mod=job.module;
        HRESULT hr=RoInitialize(RO_INIT_MULTITHREADED);
        if(SUCCEEDED(hr)){
            try{job.run(fetch);}catch(...){}
            RoUninitialize();
        }
        job.done=true;
    }
    FreeLibraryAndExitThread(mod,0);
}
inline std::shared_ptr<Job> start(const fs::path& root)try{
    auto job=std::make_shared<Job>();
    job->file=root/L"CEC Workspace"/L"apps-v1.json";
    auto arg=new std::shared_ptr<Job>(job);
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,reinterpret_cast<LPCWSTR>(&worker),&job->module)){
        delete arg;return {};
    }
    auto thread=CreateThread(nullptr,0,worker,arg,0,nullptr);
    if(!thread){FreeLibrary(job->module);delete arg;return {};}
    CloseHandle(thread);return job;
}catch(...){return {};}
}
