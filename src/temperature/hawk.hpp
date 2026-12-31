#pragma once
#include "source.hpp"
#include "driver_path.hpp"
#include "driver_resource.hpp"
#include "file_access.hpp"
#include "stage_result.hpp"
#include "legacy_session_identity.hpp"
#include <memory>
#include <cwchar>
#include <iterator>
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <winsvc.h>
#include <winioctl.h>
#include <bcrypt.h>
#include <wintrust.h>
#include <softpub.h>
#include <cpuid.h>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <string>

namespace tb {
namespace hawk_detail {
// HAWK 1.0.0 ABI, matching the public BlackSharp.Driver source.
inline constexpr DWORD InitControl=CTL_CODE(0x8000,0x802,METHOD_BUFFERED,FILE_READ_ACCESS|FILE_WRITE_ACCESS);
inline constexpr DWORD CpuReadControl=CTL_CODE(0x8000,0x858,METHOD_BUFFERED,FILE_READ_ACCESS);
inline constexpr std::uint32_t DtsRegister=0x19C;
inline constexpr std::uint32_t TargetRegister=0x1A2;
inline constexpr DWORD DriverBytes=176840;
inline constexpr std::array<unsigned char,32> DriverSha{{
  0x9b,0xb1,0xcf,0x4d,0x42,0x9a,0xbe,0xf9,0x6d,0xa1,0xb7,0xca,0x59,0x12,0x0d,0x85,
  0x95,0x6c,0x58,0xca,0xc7,0x64,0x88,0x62,0x80,0xaf,0xe0,0x3d,0xc5,0x6a,0x59,0x35
}};
struct InitResult { std::uint32_t size,version,state,stage; std::int32_t status; std::uint32_t attempt; };
#pragma pack(push,4)
struct DtsPacket { std::uint32_t size,version; std::uint16_t group,thread; std::uint32_t selector,reserved; std::uint64_t value; };
#pragma pack(pop)
static_assert(sizeof(InitResult)==24);
static_assert(sizeof(DtsPacket)==28);
inline constexpr int bad=-1000;

inline bool initOkay(const InitResult& p,DWORD bytes){
 return bytes==sizeof(p)&&p.size==sizeof(p)&&p.version==1&&p.state==2&&p.status>=0;
}
inline int decodeTarget(std::uint64_t value){
 const int result=static_cast<int>((value>>16)&0xff);
 return result>=70&&result<=125?result:bad;
}
inline int fromDts(std::uint64_t status,int target){
 if(!(status&(std::uint64_t(1)<<31))||target<70||target>125)return bad;
 const int delta=static_cast<int>((status>>16)&0x7f);
 const int value=target-delta;
 return value>=-20&&value<=125?value:bad;
}
inline DtsPacket packetFor(std::uint16_t group,std::uint16_t thread,std::uint32_t selector){
 return {sizeof(DtsPacket),1,group,thread,selector,0,0};
}
inline bool responseOkay(const DtsPacket& p,std::uint16_t group,std::uint16_t thread,std::uint32_t selector,DWORD bytes){
 return bytes==sizeof(p)&&p.size==sizeof(p)&&p.version==1&&p.group==group&&p.thread==thread&&
        p.selector==selector&&p.reserved==0;
}

inline bool sha256Matches(HANDLE f){
 LARGE_INTEGER size{};
 BY_HANDLE_FILE_INFORMATION info{};
 if(!GetFileInformationByHandle(f,&info)||(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))||
    !GetFileSizeEx(f,&size)||size.QuadPart!=DriverBytes)return false;
 LARGE_INTEGER zero{};if(!SetFilePointerEx(f,zero,nullptr,FILE_BEGIN))return false;
 BCRYPT_ALG_HANDLE alg=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;
 bool ok=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0;
 if(ok)ok=BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0)>=0;
 unsigned char buffer[4096],digest[32];
 DWORD left=DriverBytes;
 while(ok&&left){
  DWORD got=0,need=left<sizeof(buffer)?left:DWORD(sizeof(buffer));
  ok=ReadFile(f,buffer,need,&got,nullptr)&&got==need&&BCryptHashData(hash,buffer,got,0)>=0;
  if(ok)left-=got;
 }
 if(ok)ok=BCryptFinishHash(hash,digest,sizeof(digest),0)>=0&&std::memcmp(digest,DriverSha.data(),sizeof(digest))==0;
 if(hash)BCryptDestroyHash(hash);
 if(alg)BCryptCloseAlgorithmProvider(alg,0);
 return ok;
}
inline bool sha256Bytes(const void* data,DWORD bytes){
 BCRYPT_ALG_HANDLE alg=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;
 bool ok=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0;
 if(ok)ok=BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0)>=0;
 if(ok)ok=BCryptHashData(hash,static_cast<PUCHAR>(const_cast<void*>(data)),bytes,0)>=0;
 unsigned char digest[32]{};
 if(ok)ok=BCryptFinishHash(hash,digest,sizeof(digest),0)>=0&&
          std::memcmp(digest,DriverSha.data(),sizeof(digest))==0;
 if(hash)BCryptDestroyHash(hash);
 if(alg)BCryptCloseAlgorithmProvider(alg,0);
 return ok;
}
inline bool signatureValid(const wchar_t* path,HANDLE handle){
 LARGE_INTEGER start{};
 if(!SetFilePointerEx(handle,start,nullptr,FILE_BEGIN))return false;
 WINTRUST_FILE_INFO file{};
 file.cbStruct=sizeof(file);
 file.pcwszFilePath=path;file.hFile=handle;
 WINTRUST_DATA data{};
 data.cbStruct=sizeof(data);
 data.dwUIChoice=WTD_UI_NONE;
 data.fdwRevocationChecks=WTD_REVOKE_NONE;
 data.dwUnionChoice=WTD_CHOICE_FILE;
 data.pFile=&file;
 data.dwStateAction=WTD_STATEACTION_VERIFY;
 GUID action=WINTRUST_ACTION_GENERIC_VERIFY_V2;
 const LONG status=WinVerifyTrust(nullptr,&action,&data);
 data.dwStateAction=WTD_STATEACTION_CLOSE;
 WinVerifyTrust(nullptr,&action,&data);
 return status==ERROR_SUCCESS;
}
inline bool elevated(){
 SID_IDENTIFIER_AUTHORITY authority=SECURITY_NT_AUTHORITY;
 PSID admin=nullptr;
 if(!AllocateAndInitializeSid(&authority,2,SECURITY_BUILTIN_DOMAIN_RID,DOMAIN_ALIAS_RID_ADMINS,
                              0,0,0,0,0,0,&admin))return false;
 BOOL member=FALSE;const BOOL ok=CheckTokenMembership(nullptr,admin,&member);
 FreeSid(admin);
 return ok&&member;
}
inline TempStatus statusForError(DWORD error){
 return error==ERROR_ACCESS_DENIED||error==ERROR_PRIVILEGE_NOT_HELD?TempStatus::PermissionDenied:TempStatus::Unavailable;
}
inline bool intelDts(){
 std::uint32_t a=0,b=0,c=0,d=0;
 if(!__get_cpuid(0,&a,&b,&c,&d)||b!=0x756e6547||d!=0x49656e69||c!=0x6c65746e)return false;
 if(!__get_cpuid(6,&a,&b,&c,&d)||!(a&1))return false;
 return true;
}

struct Handle {
 HANDLE h{};
 explicit Handle(HANDLE value=nullptr):h(value){}
 Handle(const Handle&)=delete;
 bool good() const {return h && h!=INVALID_HANDLE_VALUE;}
 ~Handle(){if(good())CloseHandle(h);}
};
inline bool verifiedBytes(HANDLE h){return sha256Matches(h);}
#include "driver_stage.inc"
}

class HawkTemperature final: public TemperatureSource {
 static constexpr wchar_t ServiceName[]=L"TaskbarMonitorHawk";
 static constexpr wchar_t ServiceDisplay[]=L"TaskbarMonitor HAWK temperature session";
 struct Lane { std::uint16_t group{},thread{}; int target=hawk_detail::bad; };
 HANDLE device_=nullptr;
 hawk_detail::PortableStage stage_;
 const wchar_t* step_=L"权限";
 DWORD error_{};
 bool clean_=true;
 SC_HANDLE scm_=nullptr;
 SC_HANDLE service_=nullptr;
 bool serviceOwned_=false;
 bool ioBroken_=false;

 std::array<Lane,256> lanes_{};
 unsigned count_=0;
 TempStatus startup_=TempStatus::Unavailable;

HANDLE sessionLease_=nullptr;
bool acquireLease() noexcept {
 if(sessionLease_)return true;
 SetLastError(ERROR_SUCCESS);HANDLE h=CreateEventW(nullptr,TRUE,FALSE,L"Global\\DailyEmo.TaskbarMonitor.Hawk.Session1");
 if(!h)return false;const DWORD code=GetLastError();if(code==ERROR_ALREADY_EXISTS){CloseHandle(h);return false;}
 sessionLease_=h;return true;
}

// Recognize an existing legacy session only for graceful retirement, never to open its device.
bool verifiedLegacyClose(const wchar_t* text) noexcept {
 session_recovery::Mark m{};if(!session_recovery::parse(text,m))return false;
 BY_HANDLE_FILE_INFORMATION info{};if(!stage_.reader.good()||!GetFileInformationByHandle(stage_.reader.h,&info)||info.nNumberOfLinks!=1||
    (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))||info.dwVolumeSerialNumber!=m.volume||
    ((static_cast<std::uint64_t>(info.nFileIndexHigh)<<32)|info.nFileIndexLow)!=m.index)return false;
 HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,m.pid);
 if(!process)return GetLastError()==ERROR_INVALID_PARAMETER;
 FILETIME b{},e{},k{},u{};bool dead=GetProcessTimes(process,&b,&e,&k,&u)&&
    (((static_cast<std::uint64_t>(b.dwHighDateTime)<<32)|b.dwLowDateTime)!=m.born||WaitForSingleObject(process,0)==WAIT_OBJECT_0);
 CloseHandle(process);return dead;
}
#include "orphan_retirement.inc"
  static constexpr DWORD StateUnknown=0xffffffffu;
  DWORD serviceState() const noexcept {
   SERVICE_STATUS_PROCESS s{};DWORD n=0;
   if(!service_||!QueryServiceStatusEx(service_,SC_STATUS_PROCESS_INFO,reinterpret_cast<LPBYTE>(&s),sizeof(s),&n)||
      s.dwServiceType!=SERVICE_KERNEL_DRIVER)return StateUnknown;
   return s.dwCurrentState;
  }
  bool waitState(DWORD wanted,DWORD timeout) const noexcept {
   const ULONGLONG end=GetTickCount64()+timeout;
   for(;;){
    const DWORD state=serviceState();
    if(state==wanted)return true;
    if(state==StateUnknown||(state==SERVICE_STOPPED&&wanted!=SERVICE_STOPPED)||GetTickCount64()>=end)return false;
    Sleep(10);
   }
  }
 void cleanup() noexcept {
  if(device_){CloseHandle(device_);device_=nullptr;}
  bool removed=false;
  if(service_&&serviceOwned_){
   DWORD state=serviceState();
   if(state==SERVICE_START_PENDING&&waitState(SERVICE_RUNNING,6000))state=serviceState();
   if(state==SERVICE_RUNNING){
    SERVICE_STATUS ignored{};
    if(ControlService(service_,SERVICE_CONTROL_STOP,&ignored)||GetLastError()==ERROR_SERVICE_NOT_ACTIVE)waitState(SERVICE_STOPPED,6000);
   }else if(state==SERVICE_STOP_PENDING)waitState(SERVICE_STOPPED,6000);
   if(serviceState()==SERVICE_STOPPED&&(DeleteService(service_)||GetLastError()==ERROR_SERVICE_MARKED_FOR_DELETE))removed=true;
  }
  if(service_){CloseServiceHandle(service_);service_=nullptr;}
  if(scm_){CloseServiceHandle(scm_);scm_=nullptr;}
  if(serviceOwned_&&!removed){stage_.retain();clean_=false;}
  if(!stage_.finish())clean_=false;
  stage_.parents.reset();
  serviceOwned_=false;
  if(sessionLease_){CloseHandle(sessionLease_);sessionLease_=nullptr;}
 }
 void fail(TempStatus state,DWORD error=0) noexcept {
  error_=error;startup_=error?hawk_detail::statusForError(error):state;
  cleanup();
 }
 bool enumerateCores() noexcept {
  if(!hawk_detail::intelDts())return false;
  alignas(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX) unsigned char data[8192]{};
  DWORD bytes=sizeof(data);
  if(!GetLogicalProcessorInformationEx(RelationProcessorCore,
        reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(data),&bytes))return false;
  constexpr DWORD minimum=offsetof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX,Processor)+
                           offsetof(PROCESSOR_RELATIONSHIP,GroupMask)+sizeof(GROUP_AFFINITY);
  unsigned at=0;
  for(DWORD offset=0;offset<bytes;){
   if(bytes-offset<minimum)return false;
   const auto* p=reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(data+offset);
   if(p->Size<minimum||p->Size>bytes-offset||p->Relationship!=RelationProcessorCore)return false;
   offset+=p->Size;
   bool first=true;
   for(WORD g=0;g<p->Processor.GroupCount;++g){
    const GROUP_AFFINITY& mask=p->Processor.GroupMask[g];
    if(!mask.Mask||mask.Group>0xffff)continue;
    if(at>=lanes_.size())return false;
    lanes_[at++]={static_cast<std::uint16_t>(mask.Group),
                  static_cast<std::uint16_t>(std::countr_zero(static_cast<std::uint64_t>(mask.Mask)))};
    first=false;
    break;
   }
   if(first)return false;
  }
  count_=at;
  return at>0;
 }
  bool transfer(bool init,const hawk_detail::DtsPacket& input,hawk_detail::InitResult& outInit,
                hawk_detail::DtsPacket& outPacket,DWORD timeout) noexcept {
   struct Pending {
    OVERLAPPED ov{};
    hawk_detail::DtsPacket packet{};
    hawk_detail::InitResult init{};
    HANDLE event{};
   };
   if(ioBroken_){SetLastError(ERROR_TIMEOUT);return false;}
   auto* q=new(std::nothrow) Pending;
   if(!q){SetLastError(ERROR_NOT_ENOUGH_MEMORY);return false;}
   q->event=CreateEventW(nullptr,TRUE,FALSE,nullptr);
   if(!q->event){delete q;SetLastError(ERROR_NOT_ENOUGH_MEMORY);return false;}
   q->ov.hEvent=q->event;
   if(!init)q->packet=input;
   DWORD got=0;
   BOOL ok=DeviceIoControl(device_,init?hawk_detail::InitControl:hawk_detail::CpuReadControl,
                           init?nullptr:&q->packet,init?0:sizeof(q->packet),
                           init?static_cast<void*>(&q->init):static_cast<void*>(&q->packet),
                           init?sizeof(q->init):sizeof(q->packet),&got,&q->ov);
   DWORD error=ok?ERROR_SUCCESS:GetLastError();
   bool abandoned=false;
   if(!ok&&error==ERROR_IO_PENDING){
    const DWORD wait=WaitForSingleObject(q->event,timeout);
    if(wait==WAIT_OBJECT_0){
     ok=GetOverlappedResult(device_,&q->ov,&got,FALSE)!=0;
     error=ok?ERROR_SUCCESS:GetLastError();
    }else{
     CancelIoEx(device_,&q->ov);
     if(WaitForSingleObject(q->event,400)!=WAIT_OBJECT_0){
      // The driver still owns the output buffer. Leave it reachable and stop
      // issuing further IOCTLs; process teardown will release it.
      ioBroken_=true;abandoned=true;error=ERROR_TIMEOUT;
     }else{
      (void)GetOverlappedResult(device_,&q->ov,&got,FALSE);
      error=ERROR_TIMEOUT;
     }
    }
   }
   if(ok){
    if(init)ok=hawk_detail::initOkay(q->init,got);
    else ok=hawk_detail::responseOkay(q->packet,input.group,input.thread,input.selector,got);
   }
   if(!ok&&error==ERROR_SUCCESS)error=ERROR_INVALID_DATA;
   if(ok){outInit=q->init;outPacket=q->packet;}
   if(!abandoned){CloseHandle(q->event);delete q;}
   SetLastError(error);
   return ok!=0;
  }
  bool initialize() noexcept {
   hawk_detail::InitResult init{};
   hawk_detail::DtsPacket ignored{};
   return transfer(true,{},init,ignored,1200);
  }
  bool readRegister(const Lane& lane,std::uint32_t selector,std::uint64_t& value) noexcept {
   hawk_detail::InitResult ignored{};
   hawk_detail::DtsPacket response{};
   if(!transfer(false,hawk_detail::packetFor(lane.group,lane.thread,selector),ignored,response,200))return false;
   value=response.value;
   return true;
  }
 bool prepare(const std::wstring& directory) noexcept {
  if(!hawk_detail::elevated()){fail(TempStatus::PermissionDenied);return false;}
  step_=L"EXE 路径";
  if(directory.empty()){fail(TempStatus::Unavailable);return false;}
  step_=L"Intel DTS";
  if(!enumerateCores()){fail(TempStatus::Unavailable);return false;}
  step_=L"已有测温会话";
  if(!acquireLease()){fail(TempStatus::Unavailable,GetLastError());return false;}
  const int result=stage_.Create();
  bool existing=result==hawk_detail::local_file_exists;
  using Existing=hawk_detail::PortableStage::Existing;
   const auto quality=existing?stage_.pinExisting():Existing::refused;
   if(existing&&quality==Existing::refused){step_=L"Existing driver validation";fail(TempStatus::Unavailable);return false;}
  if(!existing&&result!=hawk_detail::success){
   step_=result==hawk_detail::local_file_exists?L"已有 HAWK.sys，未覆盖":
         result==hawk_detail::integrity_or_provisioning_failure?L"驱动资源或完整性校验":
         result==hawk_detail::permission_denied?L"驱动文件权限":
         result==hawk_detail::incomplete_cleanup?L"驱动创建失败且清理不完整":L"EXE 同目录创建失败";
   if(result==hawk_detail::incomplete_cleanup)clean_=false;
   fail(TempStatus::Unavailable);return false;
  }
  step_=L"驱动签名";
  if(!hawk_detail::signatureValid(stage_.image,stage_.reader.h)){fail(TempStatus::Unavailable);return false;}
  step_=L"打开服务管理器";
  bool borrowed=false;
  if(existing){
     bool wasOurs=false;
     if(!recoverRegistration(wasOurs,quality==Existing::retirementOnly)){const auto e=GetLastError();step_=L"Previous driver session";fail(TempStatus::Unavailable,e);return false;}
     if(wasOurs){
        step_=L"释放旧测温文件";
        if(!stage_.releaseForReplacement()){const auto e=GetLastError();fail(TempStatus::Unavailable,e);return false;}
        step_=L"重新释放测温文件";
        if(stage_.CreateImage()!=hawk_detail::success||!hawk_detail::signatureValid(stage_.image,stage_.reader.h)){fail(TempStatus::Unavailable);return false;}
      }
     if(!wasOurs&&quality!=Existing::trusted){step_=L"旧文件不可用于加载";fail(TempStatus::Unavailable);return false;}
      borrowed=!wasOurs; // service-absent verified file is read-only, not claimed for deletion
  }
  scm_=OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT|SC_MANAGER_CREATE_SERVICE);
  if(!scm_){fail(TempStatus::Unavailable,GetLastError());return false;}
  step_=L"创建临时服务";
  service_=CreateServiceW(scm_,ServiceName,borrowed?BorrowedDisplay:ServiceDisplay,
    SERVICE_START|SERVICE_STOP|SERVICE_QUERY_STATUS|DELETE,
    SERVICE_KERNEL_DRIVER,SERVICE_DEMAND_START,SERVICE_ERROR_NORMAL,
    stage_.image,nullptr,nullptr,nullptr,nullptr,nullptr);
  if(!service_){fail(TempStatus::Unavailable,GetLastError());return false;}
  serviceOwned_=true;step_=L"启动驱动";
  if(!StartServiceW(service_,0,nullptr)){fail(TempStatus::Unavailable,GetLastError());return false;}
  if(!waitState(SERVICE_RUNNING,6000)){fail(TempStatus::Unavailable);return false;}
  step_=L"打开 HAWK 设备";DWORD error=0;
  for(unsigned i=0;i<25&&!device_;++i){
   device_=CreateFileW(L"\\\\?\\GLOBALROOT\\Device\\HAWK",GENERIC_READ|GENERIC_WRITE,
                       FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
   if(device_==INVALID_HANDLE_VALUE){device_=nullptr;error=GetLastError();Sleep(10);}
  }
  if(!device_){fail(TempStatus::Unavailable,error);return false;}
  step_=L"初始化 HAWK";
  if(!initialize()){fail(TempStatus::Unavailable,GetLastError());return false;}
  step_=L"等待有效核心读数";startup_=TempStatus::Valid;
  return true;
 }
 public:
 explicit HawkTemperature(const std::wstring& directory){prepare(directory);}
 HawkTemperature(const HawkTemperature&)=delete;
 HawkTemperature& operator=(const HawkTemperature&)=delete;
 ~HawkTemperature(){cleanup();}
 bool close() noexcept {cleanup();return clean_;}
 bool ready() const noexcept{return startup_==TempStatus::Valid && device_;}
 std::wstring diagnostic() const {
   std::wstring msg(step_);
   if(error_)msg+=L" (Win32 "+std::to_wstring(error_)+L")";
   if(!clean_)msg+=L" · 清理未完成";
   return msg;
 }
 Temperature read(std::uint64_t sequence) noexcept override {
  Temperature result{};result.sequence=sequence;result.count=count_;
  result.cores.fill(std::numeric_limits<double>::quiet_NaN());
  result.cpu=std::numeric_limits<double>::quiet_NaN();
  if(!device_){result.status=startup_;return result;}
  bool any=false;bool denied=false;double peak=-std::numeric_limits<double>::infinity();
  for(unsigned i=0;i<count_;++i){
   Lane& lane=lanes_[i];
   if(lane.target==hawk_detail::bad){
    std::uint64_t targetValue=0;
    if(readRegister(lane,hawk_detail::TargetRegister,targetValue)){
     const int decoded=hawk_detail::decodeTarget(targetValue);
     if(decoded!=hawk_detail::bad)lane.target=decoded;
    }
   }
   if(lane.target==hawk_detail::bad)continue;
   std::uint64_t statusValue=0;
    if(!readRegister(lane,hawk_detail::DtsRegister,statusValue)){
     if(hawk_detail::statusForError(GetLastError())==TempStatus::PermissionDenied)denied=true;
    continue;
   }
   const int value=hawk_detail::fromDts(statusValue,lane.target);
   if(value==hawk_detail::bad)continue;
   result.cores[i]=static_cast<double>(value);
   peak=peak>value?peak:value;
   any=true;
  }
  if(any){result.status=TempStatus::Valid;result.cpu=peak;}
  else result.status=denied?TempStatus::PermissionDenied:TempStatus::Unavailable;
  return result;
 }
};
}
