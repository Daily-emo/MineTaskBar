#pragma once
#include <sddl.h>
#include <cstring>
#include "logon_settings.hpp"
namespace taskbar::startup_cleanup {
using namespace tb::cleanup_shape;
using TK=tb::logon_task::CleanupTaskKind;
using TV=tb::logon_task::CleanupTaskView;
struct Run{RunKind kind=RunKind::unreadable;std::wstring raw,path;HRESULT hr=E_FAIL;};
inline Run readRun(const std::wstring& image){
 Run r;wchar_t val[32768]{};DWORD bytes=sizeof(val),type{};
 auto err=RegGetValueW(HKEY_CURRENT_USER,logon::Key,logon::Value,RRF_RT_REG_SZ|RRF_NOEXPAND,&type,val,&bytes);
 if(err==ERROR_FILE_NOT_FOUND||err==ERROR_PATH_NOT_FOUND){r.kind=RunKind::missing;r.hr=S_OK;return r;}
 if(err==ERROR_UNSUPPORTED_TYPE){r.kind=RunKind::foreign;r.hr=S_OK;return r;}
 if(err!=ERROR_SUCCESS){r.hr=HRESULT_FROM_WIN32(err);return r;}
 if(bytes<sizeof(wchar_t)||bytes%sizeof(wchar_t)||std::wcslen(val)+1!=bytes/sizeof(wchar_t)){r.kind=RunKind::foreign;r.hr=S_OK;return r;}
 r.raw=val;r.kind=runShape(r.raw,image,r.path);r.hr=S_OK;return r;
}
struct View{Run run;TV task;StartupCase mode=StartupCase::error;HRESULT hr=E_FAIL;};
inline View read(const std::wstring& image){
 View v;v.run=readRun(image);tb::logon_task::Task q;v.task=q.inspectForClose(image);
 auto tk= v.task.kind==TK::missing?TaskShape::missing:v.task.kind==TK::current?TaskShape::current:
          v.task.kind==TK::stale?TaskShape::stale:v.task.kind==TK::unknown?TaskShape::foreign:TaskShape::unreadable;
 v.mode=combined(v.run.kind,tk,!eq(v.run.path,image));v.hr=FAILED(v.run.hr)?v.run.hr:v.task.hr;return v;
}
inline std::wstring hrMessage(HRESULT hr){
 wchar_t code[16]{};std::swprintf(code,std::size(code),L"0x%08lX",static_cast<unsigned long>(hr));
 return (hr==E_ACCESSDENIED?std::wstring(L"无读取或修改权限："):std::wstring(L"Windows 返回："))+code;
}
inline bool recovery(const View& v){return v.mode==StartupCase::cleanupOnly||v.mode==StartupCase::keepOrClose;}
inline std::wstring note(const View& v){
 switch(v.mode){
 case StartupCase::error:return hrMessage(v.hr);
 case StartupCase::unknown:return L"启动项归属不明，未修改。";
 case StartupCase::cleanupOnly:case StartupCase::keepOrClose:{
    const auto& path=v.task.kind==TK::stale?v.task.path:v.run.path;
    auto shortName=std::wstring(leaf(path));return (v.mode==StartupCase::keepOrClose?std::wstring(L"重复启动项："):std::wstring(L"旧启动项："))+shortName;
 }
 default:return {};}
}
inline HRESULT removeRun(const View& seen,const std::wstring& image){
 const auto fresh=readRun(image);if(FAILED(fresh.hr))return fresh.hr;if(fresh.kind==RunKind::missing)return S_OK;
 if(seen.run.kind!=RunKind::owned||fresh.kind!=RunKind::owned||fresh.raw!=seen.run.raw)return HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
 auto err=RegDeleteKeyValueW(HKEY_CURRENT_USER,logon::Key,logon::Value);if(err!=ERROR_FILE_NOT_FOUND&&err!=ERROR_SUCCESS)return HRESULT_FROM_WIN32(err);
 const auto after=readRun(image);return after.kind==RunKind::missing?S_OK:FAILED(after.hr)?after.hr:E_FAIL;
}
// keepCurrent=true only retains a previously registered, still-matching task. Never run/create/replace.
template<class Read,class DropTask,class DropRun>
inline bool repairUsing(bool keepCurrent,const std::wstring& image,const View& seen,std::wstring& why,Read&& readFn,DropTask&& dropTask,DropRun&& dropRun){
 if(!recovery(seen)||(keepCurrent&&seen.mode!=StartupCase::keepOrClose)){why=L"请先关闭旧启动项。";return false;}
 const auto now=readFn(image);if(FAILED(now.hr)){why=hrMessage(now.hr);return false;}
 if(now.mode!=seen.mode||now.run.raw!=seen.run.raw||now.task.kind!=seen.task.kind||!eq(now.task.path,seen.task.path)){why=L"启动项已变化，请重开设置。";return false;}
 if(!keepCurrent&&now.task.kind!=TK::missing){auto h=dropTask(image,now.task);if(FAILED(h)){why=hrMessage(h);return false;}}
 if(now.run.kind==RunKind::owned){auto h=dropRun(now,image);if(FAILED(h)){why=hrMessage(h);return false;}}
 const auto after=readFn(image);if(after.mode!=(keepCurrent?StartupCase::scheduled:StartupCase::off)){why=FAILED(after.hr)?hrMessage(after.hr):L"未完成，请重开设置核对。";return false;}return true;
}

inline bool repair(bool keepCurrent,const std::wstring& image,const View& seen,std::wstring& why){
 return repairUsing(keepCurrent,image,seen,why,read,[](const auto& path,const auto& task){tb::logon_task::Task q;return q.removeForClose(path,task);},removeRun);
}

// This receipt is data, not an executable registration. Only changed legacy values get a receipt.
inline HRESULT backupRun(const std::wstring& image,const Run& r){
 if(r.kind!=RunKind::owned||r.raw.empty()||r.raw.size()>32767)return E_INVALIDARG;
 std::uint64_t tag=14695981039346656037ull;for(wchar_t c:r.raw){tag^=static_cast<unsigned>(c);tag*=1099511628211ull;}
 wchar_t suffix[80]{};std::swprintf(suffix,std::size(suffix),L"\\TaskbarMonitor.startup-recovery-%016llX.txt",static_cast<unsigned long long>(tag));
 const auto file=std::wstring(dir(image))+suffix;const std::wstring receipt=std::wstring(L"\uFEFFHKCU\\")+logon::Key+L"\r\n"+logon::Value+L"\r\nREG_SZ\r\n"+r.raw+L"\r\n";
 const DWORD size=static_cast<DWORD>(receipt.size()*sizeof(wchar_t));DWORD count{};HRESULT hr=S_OK;
 HANDLE h=CreateFileW(file.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(h==INVALID_HANDLE_VALUE){auto e=GetLastError();if(e!=ERROR_FILE_EXISTS&&e!=ERROR_ALREADY_EXISTS)return HRESULT_FROM_WIN32(e);
  h=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
  if(h==INVALID_HANDLE_VALUE)return HRESULT_FROM_WIN32(GetLastError());BY_HANDLE_FILE_INFORMATION info{};LARGE_INTEGER got{};
  if(!GetFileInformationByHandle(h,&info)||!GetFileSizeEx(h,&got))hr=HRESULT_FROM_WIN32(GetLastError());
  else if((info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))||info.nNumberOfLinks!=1||got.QuadPart!=size)hr=HRESULT_FROM_WIN32(ERROR_FILE_EXISTS);
  else{std::wstring content(receipt.size(),L'\0');if(!ReadFile(h,content.data(),size,&count,nullptr))hr=HRESULT_FROM_WIN32(GetLastError());
    else if(count!=size||content!=receipt)hr=HRESULT_FROM_WIN32(ERROR_FILE_EXISTS);}
 } else {
  if(!WriteFile(h,receipt.data(),size,&count,nullptr))hr=HRESULT_FROM_WIN32(GetLastError());
  else if(count!=size)hr=HRESULT_FROM_WIN32(ERROR_WRITE_FAULT);else if(!FlushFileBuffers(h))hr=HRESULT_FROM_WIN32(GetLastError());
 }
 CloseHandle(h);return hr;
}
// Read-only unless an existing usable task and an independently identified redundant Run coexist.
// QAs can inject in-memory reads/backup/repair to exercise the same production flow without any startup registration.
template<class ReadRun,class Read,class Backup,class Repair>
inline void reconcile(const std::wstring& image,ReadRun&& readRunFn,Read&& readFn,Backup&& backupFn,Repair&& repairFn){
 if(image.empty())return;const auto quick=readRunFn(image);if(quick.kind!=RunKind::owned)return;
 const auto both=readFn(image);if(both.mode!=StartupCase::keepOrClose||both.run.raw!=quick.raw)return;
 if(FAILED(backupFn(image,both.run)))return;std::wstring why;repairFn(true,image,both,why);
}
inline void onLaunch(const std::wstring& image) noexcept {
 try{reconcile(image,readRun,read,backupRun,repair);}catch(...){/* Optional remediation cannot prevent the taskbar from starting. */}
}
}
