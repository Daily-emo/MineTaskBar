#pragma once
#include "../core/model.hpp"
#include "history_commit.hpp"
#include <windows.h>
namespace tb {
inline std::wstring exeDir(){
    std::wstring buf(32768,L'\0');auto n=GetModuleFileNameW(nullptr,buf.data(),DWORD(buf.size()));
    if(!n||n>=buf.size())return {};
    buf.resize(n);auto s=buf.rfind(L'\\');return s==buf.npos?L"":buf.substr(0,s);
}
namespace ini_detail {
inline constexpr wchar_t defaultTarget[]=L"RamCleaner.exe";
using W=std::wstring_view;
inline W trim(W s){auto a=s.find_first_not_of(L" \t\r");if(a==W::npos)return {};return s.substr(a,s.find_last_not_of(L" \t\r")-a+1);}
inline bool eq(W s,W t){return s.size()==t.size()&&(s.empty()||CompareStringOrdinal(s.data(),int(s.size()),t.data(),int(t.size()),TRUE)==CSTR_EQUAL);}
inline bool decode(const std::string& in,std::wstring& out){
    out.clear();auto s=std::string_view(in);
    if(s.starts_with("\xff\xfe")){s.remove_prefix(2);if(s.size()%2)return false;out.resize(s.size()/2);if(s.size())memcpy(out.data(),s.data(),s.size());}
    else {
        if(s.starts_with("\xfe\xff")) return false;
        const bool utf8=s.starts_with("\xef\xbb\xbf");if(utf8)s.remove_prefix(3);
        if(!s.empty()){int c=MultiByteToWideChar(utf8?CP_UTF8:CP_ACP,utf8?MB_ERR_INVALID_CHARS:0,s.data(),int(s.size()),nullptr,0);
            if(c<=0)return false;out.resize(c);if(!MultiByteToWideChar(utf8?CP_UTF8:CP_ACP,utf8?MB_ERR_INVALID_CHARS:0,s.data(),int(s.size()),out.data(),c))return false;}
    }
    return out.find(L'\0')==std::wstring::npos;
}
inline bool valid(const std::string& bytes){std::wstring text;return decode(bytes,text);}
inline bool readFile(const std::wstring& name,std::string& bytes,bool& exists){
    storageio::Handle f(CreateFileW(name.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
    exists=bool(f);if(!exists)return GetLastError()==ERROR_FILE_NOT_FOUND;
    return journal::readHandle(f.value,bytes,journal::cap);
}
struct Values {unsigned ms=400;std::wstring app=defaultTarget;bool hw=true;};
inline bool format(W text,Values* load,const Values* save,std::wstring& out){
    const W nl=text.find(L"\r\n")!=W::npos?L"\r\n":text.find(L'\n')!=W::npos?L"\n":L"\r\n";
    std::wstring keys;
    auto add=[&](W name,W value){keys+=name;keys+=L"=";keys+=value;keys+=nl;};
    if(save){if(save->ms!=400)add(L"RefreshMs",std::to_wstring(save->ms));if(!save->hw)add(L"CpuSource",L"SystemTotal");if(!eq(save->app,defaultTarget))add(L"DoubleClickPath",save->app);}
    bool active=false,inserted=false,other=false;unsigned seen=0;
    for(size_t i=0;i<text.size();){
        size_t end=text.find(L'\n',i);end=end==W::npos?text.size():end+1;
        W raw=text.substr(i,end-i);i=end;W line=trim(raw.ends_with(L'\n')?raw.substr(0,raw.size()-1):raw);
        if(line.size()>1&&line.front()==L'['&&line.back()==L']'){
            active=eq(trim(line.substr(1,line.size()-2)),L"TaskbarMonitor");other|=!active;
            if(save){out+=raw;if(active&&!inserted){if(!keys.empty()){if(!raw.ends_with(L'\n'))out+=nl;out+=keys;}inserted=true;}}
            continue;
        }
        const auto p=line.find(L'=');unsigned key=0;
        if(active&&p!=W::npos){const W name=trim(line.substr(0,p));key=eq(name,L"RefreshMs")?1:eq(name,L"CpuSource")?2:eq(name,L"DoubleClickPath")?4:0;}
        if(!key){other|=!line.empty();if(save)out+=raw;continue;}
        if(load&&!(seen&key)){W v=trim(line.substr(p+1));if(v.size()>=2&&(v.front()==L'"'||v.front()==L'\'')&&v.back()==v.front())v=v.substr(1,v.size()-2);
            if(key==1){unsigned n=0;for(auto c:v){if(c<L'0'||c>L'9'||n>1000){n=0;break;}n=n*10+(c-L'0');}if(validPeriod(n))load->ms=n;}
            else if(key==2)load->hw=!eq(v,L"SystemTotal");
            else load->app=v;seen|=key;
        }
    }
    if(save&&!inserted&&!keys.empty()){if(!out.empty()&&!out.ends_with(L'\n'))out+=nl;out+=L"[TaskbarMonitor]";out+=nl;out+=keys;}
    return other||!keys.empty();
}
inline bool pending(const std::wstring& path){return GetFileAttributesW((path+L".redo").c_str())!=INVALID_FILE_ATTRIBUTES;}
}
struct Settings{
    std::wstring file,target{ini_detail::defaultTarget};unsigned period{400};bool hardwareMonitor=true;
    explicit Settings(const std::wstring& dir):file(dir+L"\\TaskbarMonitor.ini"){
        if(dir.empty())return;
        if(ini_detail::pending(file)){storageio::Handle g(storageio::transaction(file));if(!g||!journal::recover(file,ini_detail::valid))return;}
        std::string raw;bool exists;std::wstring text,unused;
        if(!ini_detail::readFile(file,raw,exists)||!exists||!ini_detail::decode(raw,text))return;
        ini_detail::Values v;ini_detail::format(text,&v,nullptr,unused);period=v.ms;target=std::move(v.app);hardwareMonitor=v.hw;
    }
    bool save(unsigned n,const std::wstring& t){return save(n,t,hardwareMonitor);}
    bool save(unsigned n,const std::wstring& t,bool hw){
        if(!validPeriod(n)||t.size()>32764||std::any_of(t.begin(),t.end(),[](wchar_t c){return c<32||c==L'"';}))return false;
        // Compare against the file under the transaction lock, not a worker's startup snapshot.
        storageio::Handle guard(storageio::transaction(file));if(!guard||!journal::recover(file,ini_detail::valid))return false;
        std::string original;bool exists;std::wstring text,next;
        if(!ini_detail::readFile(file,original,exists)||!ini_detail::decode(original,text))return false;
        ini_detail::Values desired{n,t,hw};
        if(!ini_detail::format(text,nullptr,&desired,next)){
            if(exists&&!DeleteFileW(file.c_str()))return false;
        }else if(next!=text){
            std::string body("\xff\xfe",2);body.append(reinterpret_cast<const char*>(next.data()),next.size()*sizeof(wchar_t));
            auto result=journal::commit(file,original,exists,body);
            if(result==journal::Outcome::Failed||(result==journal::Outcome::DurableRedo&&!journal::recover(file,ini_detail::valid)))return false;
        }
        period=n;target=t;hardwareMonitor=hw;return true;
    }
};
}