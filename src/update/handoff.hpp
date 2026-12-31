#pragma once
#include "files.hpp"

namespace tb::update {
// Give the child only a wait/query handle to its exact parent and a readiness
// event. PID reuse is irrelevant; no process is found or stopped by name.
struct Child {
    Handle process,ready;
    DWORD wait(DWORD timeout) const{
        HANDLE objects[]={ready.h,process.h};
        return WaitForMultipleObjects(2,objects,FALSE,timeout);
    }
};
inline Child spawn(const std::wstring& image,const std::wstring& dir,const std::wstring& args){
    HANDLE duplicate{};
    auto self=GetCurrentProcess();
    if(!DuplicateHandle(self,self,self,&duplicate,SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,TRUE,0))
        throw Error{L"无法等待旧程序退出。"};
    Handle parent{duplicate};
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
    Handle ready{CreateEventW(&sa,TRUE,FALSE,nullptr)};
    SIZE_T size=0;
    InitializeProcThreadAttributeList(nullptr,1,0,&size);
    std::vector<unsigned char> storage(size);
    auto attrs=reinterpret_cast<PPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if(!ready||!size||!InitializeProcThreadAttributeList(attrs,1,0,&size))
        throw Error{L"无法初始化更新交接。"};
    struct AttrGuard{PPROC_THREAD_ATTRIBUTE_LIST p;~AttrGuard(){DeleteProcThreadAttributeList(p);}} guard{attrs};
    HANDLE allowed[]={parent.h,ready.h};
    if(!UpdateProcThreadAttribute(attrs,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,allowed,sizeof allowed,nullptr,nullptr))
        throw Error{L"无法传递更新状态。"};
    STARTUPINFOEXW si{};si.StartupInfo.cb=sizeof(si);si.lpAttributeList=attrs;
    PROCESS_INFORMATION pi{};
    auto cmd=L"\""+image+L"\" "+args+L" "+std::to_wstring(reinterpret_cast<uintptr_t>(parent.h))+
             L" "+std::to_wstring(reinterpret_cast<uintptr_t>(ready.h));
    if(!CreateProcessW(image.c_str(),cmd.data(),nullptr,nullptr,TRUE,EXTENDED_STARTUPINFO_PRESENT,
                       nullptr,dir.c_str(),&si.StartupInfo,&pi))throw Error{L"无法启动更新进程，请检查程序目录及权限。"};
    CloseHandle(pi.hThread);
    return {Handle{pi.hProcess},std::move(ready)};
}
inline void begin(Pending& plan){
    if(!plan.ownsStage||plan.ownsWorker)throw Error{L"更新任务已结束或正在交接。"};
    const auto& paths=plan.paths;
    auto original=readLock(paths.app);
    const auto bytes=readImage(original);
    if(sha256(bytes)!=plan.original||sha256(readImage(readLock(paths.stage)))!=plan.offer.sha256)
        throw Error{L"程序或暂存文件已改变，请重新检查更新。"};
    saveNew(paths.worker,bytes);plan.ownsWorker=true;
    auto worker=readLock(paths.worker);
    if(sha256(readImage(worker))!=plan.original)throw Error{L"更新助手校验失败。"};
    const auto args=std::wstring(applyFlag)+paths.id+L" "+
                    versionText(plan.offer.version)+L" "+plan.offer.sha256;
    auto child=spawn(paths.worker,paths.dir,args);
    if(child.wait(15000)!=WAIT_OBJECT_0)throw Error{L"更新助手未就绪，原程序继续运行。"};
    plan.ownsWorker=plan.ownsStage=false;
}
inline std::wstring_view token(std::wstring_view& args){
    auto pos=args.find(L' ');auto part=args.substr(0,pos);
    args.remove_prefix(pos==args.npos?args.size():pos+1);return part;
}
inline HANDLE handleArgument(std::wstring_view s){
    uintptr_t n=0;
    if(s.empty()||s.size()>10)return nullptr;
    for(auto c:s){
        if(c<L'0'||c>L'9')return nullptr;
        n=n*10+unsigned(c-L'0');
    }
    auto h=reinterpret_cast<HANDLE>(n);
    DWORD flags{};
    return h&&GetHandleInformation(h,&flags)&&(flags&HANDLE_FLAG_INHERIT)?h:nullptr;
}
struct Parent {
    Handle process,ready;
    static Parent accept(std::wstring_view args,const std::wstring& expected){
        auto h=handleArgument(token(args)),event=handleArgument(args);
        if(!h||!event||h==event||!equalPath(imagePath(h),expected)||WaitForSingleObject(h,0)!=WAIT_TIMEOUT||
           WaitForSingleObject(event,0)!=WAIT_TIMEOUT)throw Error{L"无效的更新会话。"};
        const auto pid=GetProcessId(h);
        DWORD us{},them{};
        FILETIME parent{},child{},end{},kernel{},user{};
        if(!pid||pid==GetCurrentProcessId()||!ProcessIdToSessionId(pid,&them)||
           !ProcessIdToSessionId(GetCurrentProcessId(),&us)||us!=them||
           !GetProcessTimes(h,&parent,&end,&kernel,&user)||
           !GetProcessTimes(GetCurrentProcess(),&child,&end,&kernel,&user)||CompareFileTime(&parent,&child)>0||
           !SetHandleInformation(h,HANDLE_FLAG_INHERIT,0)||!SetHandleInformation(event,HANDLE_FLAG_INHERIT,0))
            throw Error{L"更新交接进程无效。"};
        return {Handle{h},Handle{event}};
    }
};
inline bool hasDigest(const std::wstring& file,const std::wstring& digest) noexcept{
    try{return sha256(readImage(readLock(file)))==digest;}catch(...){return false;}
}
inline void warn(const wchar_t* msg){
#ifndef MINE_UPDATE_FIXTURE
    MessageBoxW(nullptr,msg,L"MineTaskBar 更新",MB_OK|MB_ICONWARNING);
#else
    (void)msg;
#endif
}
inline bool startInstalled(const Paths& p,const std::wstring& expected){
    // Keep the checked image locked until CreateProcess has mapped it.
    auto f=readLock(p.app);
    if(sha256(readImage(f))!=expected)throw Error{L"启动前校验失败。"};
    Child child=spawn(p.app,p.dir,std::wstring(finishFlag)+p.id);
    auto result=child.wait(45000);
    if(result==WAIT_OBJECT_0)return true;
    if(result==WAIT_OBJECT_0+1)return false;
    // A busy child may still own the image. Never kill it or swap underneath it.
    warn(L"新程序尚未确认启动。已保留旧版备份，请检查程序目录。");
    return true;
}
inline bool restoreOld(const Paths& p,const std::wstring& original,const std::wstring& next){
    if(hasDigest(p.app,original))return true;
    if(!hasDigest(p.backup,original))return false;
    if(GetFileAttributesW(p.app.c_str())==INVALID_FILE_ATTRIBUTES&&GetLastError()==ERROR_FILE_NOT_FOUND){
        if(!MoveFileExW(p.backup.c_str(),p.app.c_str(),MOVEFILE_WRITE_THROUGH))return false;
    }else{
        if(!hasDigest(p.app,next)||!ReplaceFileW(p.app.c_str(),p.backup.c_str(),nullptr,0,nullptr,nullptr))return false;
    }
    return hasDigest(p.app,original);
}
// Without a resumed process there is nobody to delete the running helper.
// It is a checked byte-for-byte copy of the previous EXE. Keep it instead as
// the local recovery file, using a same-volume, no-overwrite rename by handle.
inline bool retainRecovery(const Paths& p,const std::wstring& original) noexcept {
    try{
        auto f=readLock(p.worker,true);
        if(sha256(readImage(f))!=original)return false;
        const auto name=p.worker.substr(0,p.worker.size()-4)+L".previous.bak";
        const auto n=DWORD(name.size()*sizeof(wchar_t));
        std::vector<std::uint8_t> storage(sizeof(FILE_RENAME_INFO)+n);
        auto dest=reinterpret_cast<FILE_RENAME_INFO*>(storage.data());
        dest->ReplaceIfExists=FALSE;
        dest->FileNameLength=n;
        std::memcpy(dest->FileName,name.data(),n);
        if(!SetFileInformationByHandle(f.h,FileRenameInfo,dest,DWORD(storage.size())))return false;
        return true;
    }catch(...){return false;}
}
inline int apply(std::wstring_view args){
    const auto p=Paths::fromSelf(std::wstring(token(args)),true);
    const auto version=parseVersion(token(args));
    const auto digest=std::wstring(token(args));
    if(!version||*version<=current||!isHex(digest,64))return 2;
    auto parent=Parent::accept(args,p.app);
    const auto original=sha256(readImage(readLock(p.worker)));
    if(!hasDigest(p.app,original)||GetFileAttributesW(p.backup.c_str())!=INVALID_FILE_ATTRIBUTES||
       GetLastError()!=ERROR_FILE_NOT_FOUND)return 3;
    const Offer offer{*version,0,digest};
    {auto f=readLock(p.stage);verifyImage(p.stage,readImage(f),offer);}
    if(!SetEvent(parent.ready.h))return 4;
    DWORD exit{};
    if(WaitForSingleObject(parent.process.h,90000)!=WAIT_OBJECT_0||
       !GetExitCodeProcess(parent.process.h,&exit)||exit!=committedExit){
        // A cancelled handoff is never resumed on a subsequent launch.
        removeOwned(p.stage,digest);
        if(!removeOwned(p.worker,original))retainRecovery(p,original);
        return 5;
    }
    // ReplaceFile provides a same-volume backup. Never truncate the running EXE.
    bool replaced=false;
    try{
        // Hold no file locks between attempts. Allow short scanner / shell
        // locks to clear without polling the directory at a fixed high rate.
        constexpr DWORD retryDelay[]={0,100,200,400,800,1200,1600};
        for(const auto delay:retryDelay){
            if(delay)Sleep(delay);
            if(!hasDigest(p.app,original)||!hasDigest(p.stage,digest))break;
            if(ReplaceFileW(p.app.c_str(),p.stage.c_str(),p.backup.c_str(),0,nullptr,nullptr)){replaced=true;break;}
            auto error=GetLastError();
            if(error!=ERROR_SHARING_VIOLATION&&error!=ERROR_ACCESS_DENIED)break;
        }
        if(replaced&&hasDigest(p.app,digest)&&hasDigest(p.backup,original)&&
           startInstalled(p,digest))return 0;
    }catch(...){}
    if(restoreOld(p,original,digest)){
        removeOwned(p.stage,digest);
        warn(L"新版未能替换或启动，已恢复原版。");
        try{if(startInstalled(p,original))return 6;}catch(...){}
        retainRecovery(p,original);
        warn(L"原版文件已保留，请手动重新启动。");return 7;
    }
    warn(L"更新失败，自动恢复未完成。请保留程序目录的 .bak 备份。");
    return 8;
}
struct Resume {
    Paths paths;
    Parent worker;
    std::wstring original;
    static Resume accept(std::wstring_view args){
        auto p=Paths::fromSelf(std::wstring(token(args)));
        auto worker=Parent::accept(args,p.worker);
        auto digest=sha256(readImage(readLock(p.worker)));
        return {std::move(p),std::move(worker),std::move(digest)};
    }
    bool acknowledge() const noexcept{return SetEvent(worker.ready.h)!=FALSE;}
    void cleanupAfterWorker() const noexcept{
        if(WaitForSingleObject(worker.process.h,3000)!=WAIT_OBJECT_0)return;
        removeOwned(paths.backup,original);
        removeOwned(paths.worker,original);
    }
    void running() const noexcept{
        if(acknowledge())cleanupAfterWorker();
    }
};
}
