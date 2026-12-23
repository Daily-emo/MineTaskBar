#pragma once
#include <windows.h>
#include <shlobj.h>
#include <shldisp.h>
#include <exdisp.h>
#include <servprov.h>
#include <string>
namespace tb::user_shell {
template<class T>struct Ref{T*p{};~Ref(){if(p)p->Release();}};
inline DWORD desktopPid(){DWORD pid{};GetWindowThreadProcessId(GetShellWindow(),&pid);return pid;}
inline bool ordinary(DWORD pid){
 if(!pid)return false;auto process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);if(!process)return false;
 HANDLE token{};BOOL opened=OpenProcessToken(process,TOKEN_QUERY,&token);CloseHandle(process);if(!opened)return false;
 alignas(void*) BYTE label[160]{};DWORD n{};auto ok=GetTokenInformation(token,TokenIntegrityLevel,label,sizeof label,&n);CloseHandle(token);if(!ok)return false;
 auto sid=reinterpret_cast<TOKEN_MANDATORY_LABEL*>(label)->Label.Sid;if(!IsValidSid(sid))return false;auto cnt=*GetSidSubAuthorityCount(sid);return cnt&&*GetSidSubAuthority(sid,cnt-1)<SECURITY_MANDATORY_HIGH_RID;
}
inline bool open(const std::wstring& target){
 // Dispatch from the existing non-elevated interactive desktop only; never retry from our own elevated process.
 if(target.empty())return false;const auto pid=desktopPid();if(!ordinary(pid))return false;
 Ref<IShellWindows> wins;if(FAILED(CoCreateInstance(CLSID_ShellWindows,nullptr,CLSCTX_LOCAL_SERVER,IID_PPV_ARGS(&wins.p))))return false;
 VARIANT location{},empty{};location.vt=VT_I4;location.lVal=CSIDL_DESKTOP;long hwnd{};Ref<IDispatch> desktop;
 if(wins.p->FindWindowSW(&location,&empty,SWC_DESKTOP,&hwnd,SWFO_NEEDDISPATCH,&desktop.p)!=S_OK||!desktop.p)return false;
 DWORD found{};if(!hwnd||!GetWindowThreadProcessId(reinterpret_cast<HWND>(static_cast<ULONG_PTR>(static_cast<DWORD>(hwnd))),&found)||found!=pid)return false;
 Ref<IServiceProvider> provider;Ref<IShellBrowser> browser;Ref<IShellView> view;Ref<IDispatch> folder;Ref<IShellFolderViewDual> fv;Ref<IDispatch> app;Ref<IShellDispatch2> launcher;
 if(FAILED(desktop.p->QueryInterface(IID_PPV_ARGS(&provider.p)))||FAILED(provider.p->QueryService(SID_STopLevelBrowser,IID_PPV_ARGS(&browser.p)))||
 FAILED(browser.p->QueryActiveShellView(&view.p))||FAILED(view.p->GetItemObject(SVGIO_BACKGROUND,IID_PPV_ARGS(&folder.p)))||FAILED(folder.p->QueryInterface(IID_PPV_ARGS(&fv.p)))||
 FAILED(fv.p->get_Application(&app.p))||!app.p||FAILED(app.p->QueryInterface(IID_PPV_ARGS(&launcher.p))))return false;
 auto file=SysAllocString(target.c_str());if(!file)return false;VARIANT show{};show.vt=VT_I4;show.lVal=SW_SHOWNORMAL;
 auto hr=launcher.p->ShellExecute(file,empty,empty,empty,show);SysFreeString(file);return SUCCEEDED(hr);
}
}