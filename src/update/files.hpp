#pragma once
#include "verify.hpp"
#include <algorithm>
#include <memory>
#include <utility>

namespace tb::update {
// Every operation is local to the running program's directory. Neither metadata
// nor command-line arguments supply a destination, an executable path or a URL.
inline constexpr DWORD committedExit=72;
inline constexpr wchar_t applyFlag[]=L"--apply-update ";
inline constexpr wchar_t finishFlag[]=L"--finish-update ";
inline constexpr wchar_t appFile[]=L"TaskbarMonitor.exe";
struct Handle {
    HANDLE h{};
    explicit Handle(HANDLE value=nullptr):h(value==INVALID_HANDLE_VALUE?nullptr:value){}
    Handle(const Handle&)=delete;
    Handle& operator=(const Handle&)=delete;
    Handle(Handle&& other)noexcept:h(std::exchange(other.h,nullptr)){}
    ~Handle(){if(h)CloseHandle(h);}
    explicit operator bool() const{return h!=nullptr;}
};
inline std::wstring imagePath(HANDLE process=GetCurrentProcess()){
    std::wstring path(32768,L'\0');DWORD count=DWORD(path.size());
    if(!QueryFullProcessImageNameW(process,0,path.data(),&count))return {};
    path.resize(count);return path;
}
inline bool equalPath(const std::wstring& a,const std::wstring& b){
    return !a.empty()&&CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_EQUAL;
}
inline bool isHex(std::wstring_view s,size_t n){
    return s.size()==n&&s.find_first_not_of(L"0123456789abcdef")==s.npos;
}
inline std::wstring randomId(){
    BYTE data[16]{};
    if(BCryptGenRandom(nullptr,data,sizeof data,BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)
        throw Error{L"无法创建本次更新的临时文件名。"};
    constexpr wchar_t hex[]=L"0123456789abcdef";
    std::wstring id;
    for(BYTE v:data){id+=hex[v>>4];id+=hex[v&15];}
    return id;
}
struct Paths {
    std::wstring dir,app,stage,worker,backup,id;
    static Paths fromSelf(std::wstring token,bool helper=false){
        if(!isHex(token,32))throw Error{L"更新任务无效。"};
        auto self=imagePath();auto pos=self.rfind(L'\\');
        if(pos==self.npos||self.size()>32700||self.size()<4||self[1]!=L':'||
           GetDriveTypeW(self.substr(0,3).c_str())!=DRIVE_FIXED)
            throw Error{L"仅支持本机固定磁盘上的程序更新。"};
        auto dir=self.substr(0,pos+1);
        auto prefix=dir+L"TaskbarMonitor.update-"+token;
        Paths p{dir,dir+appFile,prefix+L".part",prefix+L".exe",prefix+L".bak",token};
        if(!equalPath(self,helper?p.worker:p.app))throw Error{L"请使用原文件名 TaskbarMonitor.exe 后再更新。"};
        return p;
    }
};
inline Handle readLock(const std::wstring& path,bool disposition=false){
    Handle f{CreateFileW(path.c_str(),GENERIC_READ|(disposition?DELETE:0),FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr)};
    BY_HANDLE_FILE_INFORMATION info{};
    if(!f||GetFileType(f.h)!=FILE_TYPE_DISK||!GetFileInformationByHandle(f.h,&info)||
       info.nNumberOfLinks!=1||(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)))
        throw Error{L"程序文件无法安全打开，请关闭占用文件的程序。"};
    return f;
}
inline std::vector<std::uint8_t> readImage(const Handle& f){
    LARGE_INTEGER n{};
    if(!GetFileSizeEx(f.h,&n)||n.QuadPart<=0||n.QuadPart>32*1024*1024)
        throw Error{L"程序文件大小异常。"};
    std::vector<std::uint8_t> data(size_t(n.QuadPart)); DWORD got{};
    if(!ReadFile(f.h,data.data(),DWORD(data.size()),&got,nullptr)||got!=data.size())
        throw Error{L"读取程序文件失败。"};
    return data;
}
inline void saveNew(const std::wstring& path,std::span<const std::uint8_t> data){
    Handle output{CreateFileW(path.c_str(),GENERIC_WRITE|DELETE,0,nullptr,CREATE_NEW,
                             FILE_ATTRIBUTE_NORMAL,nullptr)};
    if(!output)throw Error{L"无法写入程序目录，请检查权限和可用空间。"};
    DWORD written{};
    if(!WriteFile(output.h,data.data(),DWORD(data.size()),&written,nullptr)||
       written!=data.size()||!FlushFileBuffers(output.h)){
        // Discard just the file we created, while its exclusive handle is held.
        FILE_DISPOSITION_INFO remove{TRUE};
        SetFileInformationByHandle(output.h,FileDispositionInfo,&remove,sizeof remove);
        throw Error{L"更新文件写入失败，原程序未改动。"};
    }
}
// Only remove the same object whose bytes were just authenticated. Do not
// reclaim a replaced name, a link, or a different program's pending files.
inline bool removeOwned(const std::wstring& path,const std::wstring& digest) noexcept {
    try{
        auto f=readLock(path,true);
        if(sha256(readImage(f))!=digest)return false;
        FILE_DISPOSITION_INFO remove{TRUE};
        return SetFileInformationByHandle(f.h,FileDispositionInfo,&remove,sizeof remove)!=FALSE;
    }catch(...){return false;}
}
struct Pending {
    Paths paths;
    Offer offer;
    std::wstring original;
    bool ownsStage{},ownsWorker{};
    Pending(Paths p,Offer o):paths(std::move(p)),offer(std::move(o)){}
    Pending(const Pending&)=delete;
    ~Pending(){
        if(ownsStage)removeOwned(paths.stage,offer.sha256);
        if(ownsWorker)removeOwned(paths.worker,original);
    }
};
inline std::unique_ptr<Pending> prepare(const Offer& offer,std::span<const std::uint8_t> bytes){
    if(offer.version<=current||!isHex(offer.sha256,64)||bytes.empty()||bytes.size()>32*1024*1024||
       (offer.size&&bytes.size()!=offer.size)||
       sha256(bytes)!=offer.sha256)throw Error{L"版本或校验值不匹配，已停止更新。"};
    auto plan=std::make_unique<Pending>(Paths::fromSelf(randomId()),offer);
    auto& paths=plan->paths;
    saveNew(paths.stage,bytes);plan->ownsStage=true;
    auto candidate=readLock(paths.stage);
    verifyImage(paths.stage,readImage(candidate),offer);
    // The plan owns the temporary payload until the helper acknowledges it.
    plan->original=sha256(readImage(readLock(paths.app)));
    return plan;
}
}
