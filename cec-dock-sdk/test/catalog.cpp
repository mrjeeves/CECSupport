#define NOMINMAX
#include <windows.h>
#include "../CECCatalog.h"
#include <iostream>
#include <fstream>
#include <stdexcept>
using namespace cec::catalog;
static void check(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
int main(int argc,char** argv)try{
    winrt::init_apartment();
    std::ifstream input("marketplace/catalog.json",std::ios::binary);
    std::string raw((std::istreambuf_iterator<char>(input)),{});
    auto list=parse(raw);
    check(!list.empty(),"authoring file");
    if(argc==2&&std::string(argv[1])=="--live"){
        auto folder=fs::temp_directory_path()/("cec-catalog-live-"+std::to_string(GetCurrentProcessId()));
        auto run=[&](){
            auto job=start(folder);
            check(bool(job),"worker creation");
            for(int n=0;n<600&&!job->done;++n)Sleep(50);
            check(job->done,"worker timeout");
            return job;
        };
        auto first=run(),second=run();
        auto& remote=first->online;
        check(remote.size()==list.size(),"live size");
        check(second->cached.size()==remote.size()&&second->online.empty(),"second client cached");
        for(size_t i=0;i<list.size();++i)
            check(list[i].key==remote[i].key&&list[i].page==remote[i].page&&list[i].title==remote[i].title&&list[i].about==remote[i].about,"live row");
        fs::remove(first->file);fs::remove(first->file.parent_path());fs::remove(folder);
        std::cout<<"PASS live worker via WinHTTP, "<<remote.size()<<" rows, shared cache in a second worker\n";return 0;
    }
    const std::string first=R"({"key":"abc","title":"App","about":"Info","page":"test"})";
    auto doc=[](std::string rows){return "{\"schema\":\"cec-apps-v1\",\"apps\":["+rows+"]}";};
    check(parse(doc(first)).size()==1,"future app");
    check(parse(doc(first+","+first)).empty(),"duplicate");
    check(parse(doc(first.substr(0,first.size()-1)+",\"exe\":\"run\"}")).empty(),"no extra fields");
    for(std::string s:{"..","-abc","https://example.com","a/b","x?y","file.exe","c--e"})
        check(parse(doc(std::string(first).replace(first.find("test"),4,s))).empty(),"page validation");
    check(parse("<html>").empty()&&parse(std::string(limit+1,'x')).empty()&&parse(doc("")).empty(),"bad input");
    auto path=fs::temp_directory_path()/("cec-catalog-"+std::to_string(GetCurrentProcessId()))/"test.json";
    int calls=0;
    Job a;a.file=path;a.run([&]{
        ++calls;
        Job peer;peer.file=path;peer.run([&]{++calls;return raw;});
        check(peer.retry==10000&&calls==1,"overlapping refresh");
        return raw;
    });
    check(a.online.size()==list.size()&&calls==1,"initial download");
    Job b;b.file=path;b.run([&]{++calls;return raw;});
    check(b.cached.size()==list.size()&&calls==1,"one shared cache");
    fs::last_write_time(path,fs::file_time_type::clock::now()-std::chrono::hours(2));
    Job c;c.file=path;c.run([&]{++calls;return std::string("offline");});
    check(c.cached.size()==list.size()&&c.online.empty()&&calls==2,"last good offline");
    Job d;d.file=path;d.run([&]{++calls;return doc(first);});
    check(d.cached.size()==list.size()&&d.online.size()==1&&calls==3,"replacement");
    fs::remove(path);fs::remove(path.parent_path());
    std::cout<<"PASS validation, new product, shared cache, offline fallback and refresh\n";
}catch(std::exception const& e){std::cerr<<e.what()<<"\n";return 1;}
