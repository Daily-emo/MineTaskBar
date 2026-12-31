// Compiles the real path/staging logic against in-memory Win32 stand-ins. No disk or service writes.
#include "../src/temperature/driver_path.hpp"
#include "../src/temperature/stage_result.hpp"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <memory>
#include <iterator>
#include <string>
#include <vector>
using namespace tb::hawk_detail;
using DWORD=std::uint32_t;
struct Object {int id=0;};
using HANDLE=Object*;
struct Handle {
    HANDLE h{};
    explicit Handle(HANDLE x=nullptr):h(x){}
    Handle(const Handle&)=delete;
    bool good()const{return h!=nullptr;}
};
struct BY_HANDLE_FILE_INFORMATION {DWORD dwFileAttributes{},nNumberOfLinks{1},dwVolumeSerialNumber{4},nFileIndexHigh{},nFileIndexLow{};};
struct FILE_DISPOSITION_INFO {bool remove;};
struct SecuritySnapshot{void*sd{};};
struct SECURITY_ATTRIBUTES{std::size_t n;void*sd;bool inherit;};
constexpr DWORD FileDispositionInfo=4,DELETE=65536,FILE_READ_ATTRIBUTES=128,FILE_SHARE_READ=1,
    FILE_SHARE_WRITE=2,FILE_SHARE_DELETE=4,FILE_FLAG_OPEN_REPARSE_POINT=0x200000,
    FILE_FLAG_BACKUP_SEMANTICS=0x02000000,FILE_ATTRIBUTE_DIRECTORY=16,FILE_ATTRIBUTE_REPARSE_POINT=1024,
    FILE_ATTRIBUTE_NORMAL=128,FILE_LIST_DIRECTORY=1,OPEN_EXISTING=3,CREATE_NEW=1,SDDL_REVISION_1=1,
    GENERIC_WRITE=0x40000000,GENERIC_READ=0x80000000,READ_CONTROL=0x20000,
    DRIVE_FIXED=3,DRIVE_REMOVABLE=2,ERROR_FILE_EXISTS=80,ERROR_ALREADY_EXISTS=183;
constexpr bool TRUE=true,FALSE=false;
#define MAKEINTRESOURCEW(v) (v)
struct Simulation {
    std::wstring exe=LR"(D:\Test Fixture\工具\TaskbarMonitor.exe)";
    std::wstring target=LR"(D:\Test Fixture\工具\HAWK.sys)";
    Object file{42},folder{100},other{101};
    DWORD failure{},drive=3;
    int erased{},calls{},dirs{},reopened{};
    bool badResource=false,substitute=false,badHash=false,shortWrite=false,noFlush=false,badAcl=false,linked=false,
         junction=false,noId=false,removeFailed=false,blocked=false;
} sim;
DWORD GetModuleFileNameW(void*,wchar_t* s,DWORD n){
    if(sim.exe.size()>=n)return n;
    std::wcscpy(s,sim.exe.c_str());return DWORD(sim.exe.size());
}
DWORD GetDriveTypeW(const wchar_t*){return sim.drive;}
HANDLE CreateFileW(const wchar_t* p,DWORD access,DWORD share,SECURITY_ATTRIBUTES* sa,DWORD mode,DWORD flags,void*){
    assert(share==FILE_SHARE_READ&&(flags&FILE_FLAG_OPEN_REPARSE_POINT));
    if(flags&FILE_FLAG_BACKUP_SEMANTICS){
        ++sim.dirs;
        assert(mode==OPEN_EXISTING&&access==FILE_LIST_DIRECTORY);
        return sim.blocked?nullptr:&sim.folder;
    }
    assert(sim.target==p);++sim.calls;
    if(mode==CREATE_NEW){assert(sa&&(access&DELETE));return sim.failure?nullptr:&sim.file;}
    assert(mode==OPEN_EXISTING&&!sa&&(access&GENERIC_READ));
    return sim.substitute?&sim.other:&sim.file;
}
void OutputDebugStringW(const wchar_t*){}
void CloseHandle(HANDLE){}
bool GetFileInformationByHandle(HANDLE h,BY_HANDLE_FILE_INFORMATION* i){
    assert(h);i->nFileIndexLow=h->id;
    if(h==&sim.folder)i->dwFileAttributes=FILE_ATTRIBUTE_DIRECTORY|(sim.junction?FILE_ATTRIBUTE_REPARSE_POINT:0);
    if(h==&sim.file&&sim.linked&&sim.calls>1)i->nNumberOfLinks=2;
    return true;
}
HANDLE ReOpenFile(HANDLE h,DWORD access,DWORD,DWORD){
    assert(h==&sim.file);++sim.reopened;
    if((access&DELETE)?sim.removeFailed:sim.noId)return nullptr;
    return h;
}
bool SetFileInformationByHandle(HANDLE h,DWORD,FILE_DISPOSITION_INFO* d,DWORD){
    assert(h==&sim.file&&d->remove);++sim.erased;return true;
}
DWORD GetLastError(){return sim.failure;}
// Additional Win32 stand-ins used by PortableStage's existing recovery path.
constexpr DWORD ERROR_SHARING_VIOLATION=32,ERROR_LOCK_VIOLATION=33,ERROR_BUSY=170,
                INVALID_FILE_ATTRIBUTES=0xffffffff,ERROR_FILE_NOT_FOUND=2,ERROR_ACCESS_DENIED=5;
void SetLastError(DWORD error){sim.failure=error;}
std::uint64_t fakeTick{};
std::uint64_t GetTickCount64(){return fakeTick;}
void Sleep(DWORD ms){fakeTick+=ms;}
DWORD GetFileAttributesW(const wchar_t*){sim.failure=ERROR_FILE_NOT_FOUND;return INVALID_FILE_ATTRIBUTES;}
HANDLE FindResourceW(void*,int id,int type){assert(id==207&&type==10);return &sim.file;}
DWORD SizeofResource(void*,HANDLE){return 176840;}
HANDLE LoadResource(void*,HANDLE h){return h;}
void* LockResource(HANDLE h){return h;}
bool ConvertStringSecurityDescriptorToSecurityDescriptorW(const wchar_t*,int,void** out,void*){*out=&sim;return true;}
bool WriteFile(HANDLE,const void*,DWORD n,DWORD* count,void*){*count=sim.shortWrite?n-1:n;return true;}
bool FlushFileBuffers(HANDLE){return !sim.noFlush;}
bool protectedDriverHandle(HANDLE){return !sim.badAcl;}
bool sha256Bytes(const void*,DWORD n){return n==176840&&!sim.badResource;}
bool verifiedBytes(HANDLE){return !sim.badHash;}
// This platform-independent fixture supplies only the original uncompressed
// payload. driver_resource.cpp exercises the production Windows codec.
constexpr DWORD DriverBytes=176840;
template<DWORD N> const void* verifiedDriverResource(const void* p,DWORD size,
    std::unique_ptr<unsigned char[]>&,bool (*verify)(const void*,DWORD)){
    return p&&size==N&&verify(p,N)?p:nullptr;
}
#include "../src/temperature/driver_stage.inc"
int main(){
    int paths=0,scenarios=0;
    auto path=[&](const wchar_t* input,const wchar_t* wanted){
        wchar_t p[512]{};std::wcscpy(p,input);
        assert(taskbar::driver_path::BesideExe(p,std::wcslen(p))==(wanted!=nullptr));
        if(wanted)assert(std::wstring_view(p)==wanted);
        ++paths;
    };
    path(LR"(D:\工具 1\!.temp\APP.exe)",LR"(D:\工具 1\!.temp\HAWK.sys)");
    path(LR"(C:\a.exe)",LR"(C:\HAWK.sys)");
    path(LR"(e:\名字 & 100%\1.exe)",LR"(e:\名字 & 100%\HAWK.sys)");
    for(auto p:{L"",L"app.exe",L"D:app.exe",LR"(D:\app\..\a.exe)",LR"(D:\.\a.exe)",
           LR"(\\server\share\a.exe)",LR"(\\?\D:\a.exe)",LR"(D:\app\)",LR"(C:\abc.exe:alt)",
           LR"(C:\app\\abc.exe)",LR"(D:\folder. \app.exe)",L"C:/a.exe"})path(p,nullptr);
    wchar_t tiny[8]=LR"(D:\x)";assert(!taskbar::driver_path::BesideExe(tiny,4));++paths;
    auto run=[&](int expected,int deleted,int attempts){
        {PortableStage s;assert(s.Create()==expected);}
        assert(sim.erased==deleted&&sim.calls==attempts);sim=Simulation{};++scenarios;
    };
    run(success,1,2);
    sim.exe=LR"(C:\App.exe)";sim.target=LR"(C:\HAWK.sys)";run(success,1,2);
    sim.failure=80;run(local_file_exists,0,1);
    sim.failure=183;run(local_file_exists,0,1);
    sim.failure=5;run(local_directory_failed,0,1);
    sim.blocked=true;run(local_directory_failed,0,0);
    sim.drive=4;run(local_directory_failed,0,0);
    sim.junction=true;run(local_directory_failed,0,0);
    sim.noId=true;run(local_directory_failed,1,1);
    sim.shortWrite=true;run(local_directory_failed,1,1);
    sim.noFlush=true;run(local_directory_failed,1,1);
    sim.badResource=true;run(integrity_or_provisioning_failure,0,0);
    sim.badHash=true;run(integrity_or_provisioning_failure,1,2);
    sim.badAcl=true;run(integrity_or_provisioning_failure,1,2);
    sim.substitute=true;run(integrity_or_provisioning_failure,1,2);
    sim.linked=true;run(integrity_or_provisioning_failure,0,2);
    {PortableStage s;assert(s.Create()==success);sim.removeFailed=true;assert(!s.finish());}
    assert(!sim.erased);sim=Simulation{};++scenarios;
    {PortableStage s;assert(s.Create()==success);s.retain();}
    assert(!sim.erased);sim=Simulation{};++scenarios;
    {PortableStage s;assert(s.Create()==success);assert(s.finish());}
    assert(sim.erased==1);++scenarios;
    std::printf("PASS %d path cases; %d simulated staging cases\n",paths,scenarios);
}
