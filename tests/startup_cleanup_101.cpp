#include <windows.h>
#include <cstdio>
#include <cwchar>
#include <cstdint>
#include "src/ui/startup_cleanup.hpp"
using namespace tb::cleanup_shape;
namespace sc=taskbar::startup_cleanup;
int errors=0, total=0;
void T(bool v,const char* label){++total;if(!v){++errors;std::printf("FAIL: %s\n",label);}}
int wmain(int argc,wchar_t** argv){
 const std::wstring image=argc>1?argv[1]:L"D:\\Program Files\\TaskbarMonitor\\TaskbarMonitor.exe";
 const auto base=std::wstring(dir(image));auto alias7=base+L"\\TaskbarMonitor(7).exe";auto alias12=base+L"\\TaskbarMonitor (12).exe";
 const auto cmd=[&](const std::wstring& i){return L"\""+i+L"\" --logon-admin";};std::wstring path;
 for(const auto& target:{image,alias7,alias12})for(const wchar_t* tail:{L"",L" --logon-admin",L" --logon-normal"})
  T(runShape(L"\""+target+L"\""+tail,image,path)==RunKind::owned&&path==target,"own current/numbered aliases and exact args");
 for(const std::wstring& p:{std::wstring(L"C:\\Foreign\\TaskbarMonitor(7).exe"),base+L"\\Other.exe",base+L"\\TaskbarMonitor(1a).exe",base+L"\\..\\TaskbarMonitor.exe",base+L"\\TaskbarMonitor().exe",base+L"\\TaskbarMonitor(7).exe:more",std::wstring(L"\\\\server\\share\\TaskbarMonitor.exe"),base+L"\\%a%\\TaskbarMonitor.exe"})
  T(runShape(cmd(p),image,path)==RunKind::foreign,"do not own outside, malformed or alternate streams");
 for(const auto& raw:{image,cmd(alias7)+L" other",L"\""+image+L"\" --scheduled-admin",L"cmd /c "+image})T(runShape(raw,image,path)==RunKind::foreign,"unsupported Run command untouched");
 using TK=sc::TK;auto taskshape=[](TK k){return k==TK::current?TaskShape::current:k==TK::missing?TaskShape::missing:k==TK::stale?TaskShape::stale:k==TK::unknown?TaskShape::foreign:TaskShape::unreadable;};
 const auto view=[&](RunKind rk,TK tk,bool old){sc::View v;v.run.kind=rk;v.run.hr=rk==RunKind::unreadable?E_ACCESSDENIED:S_OK;v.run.path=(rk==RunKind::owned?(old?alias7:image):L"");v.run.raw=v.run.path.empty()?L"":cmd(v.run.path);v.task.kind=tk;v.task.hr=tk==TK::unreadable?HRESULT_FROM_WIN32(RPC_S_SERVER_UNAVAILABLE):S_OK;v.task.path=tk==TK::stale?alias7:tk==TK::current?image:L"";v.mode=combined(rk,taskshape(tk),old);v.hr=FAILED(v.run.hr)?v.run.hr:v.task.hr;return v;};
 for(const auto rk:{RunKind::owned,RunKind::foreign,RunKind::missing,RunKind::unreadable})for(const auto tk:{TK::current,TK::missing,TK::stale,TK::unknown,TK::unreadable})for(const bool old:{false,true}){
   auto v=view(rk,tk,old);int b=0,dropR=0,dropT=0,reads=0;
   auto read=[&](auto const&){++reads;return v;};
   auto repair=[&](bool keep,auto const& i,auto const& saved,auto& why){return sc::repairUsing(keep,i,saved,why,read,[&](auto const&,auto const&){++dropT;return E_FAIL;},[&](auto const&,auto const&){++dropR;v=view(RunKind::missing,tk,false);return S_OK;});};
   sc::reconcile(image,[&](auto const&){return v.run;},read,[&](auto const&,auto const&){++b;return S_OK;},repair);
   bool eligible=rk==RunKind::owned&&tk==TK::current;T(b==eligible&&dropR==eligible&&dropT==0,"launch matrix: no scheduler edits, only back up and remove eligible redundant Run");
   T(rk==RunKind::owned||!reads,"without owned Run no scheduler COM cost");
   if(eligible)T(v.mode==StartupCase::scheduled,"valid scheduler kept");
 }
 auto orig=view(RunKind::owned,TK::current,true);
 for(int fail=0;fail<4;++fail){int b=0,d=0;auto o=orig;auto q=o.run;if(fail==0)q.raw+=L"x";if(fail==1)o.mode=StartupCase::unknown;
 sc::reconcile(image,[&](auto const&){return q;},[&](auto const&){return o;},[&](auto const&,auto const&){++b;return fail==2?E_ACCESSDENIED:S_OK;},[&](bool keep,auto const&,auto const&,auto&){T(keep,"reconcile cannot remove task");++d;});
 T(b==(fail>=2)&&d==(fail==3),"changed value or failed backup must not delete");}
 for(int f=0;f<6;++f){auto v=view(RunKind::owned,TK::stale,true);auto now=v;int dropTask=0,dropRun=0;std::wstring why;
 if(f==1){now.run.raw+=L"x";}if(f==2){now.hr=E_ACCESSDENIED;}if(f==5){now.task.kind=TK::unknown;}
 bool ok=sc::repairUsing(false,image,v,why,[&](auto const&){return now;},
 [&](auto const&,auto const&){++dropTask;if(f==3)return E_ACCESSDENIED;now=view(RunKind::owned,TK::missing,true);return S_OK;},
 [&](auto const&,auto const&){++dropRun;if(f==4)return HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION);now=view(RunKind::missing,TK::missing,false);return S_OK;});
 T((f==0)==ok&&((f==0||f==4)==(dropRun>0))&&((f==0||f==3||f==4)==(dropTask>0)),"manual cleanup state/error matrix");if(!ok)T(!why.empty(),"manual failure not mislabeled success");
 }
 {auto stale=view(RunKind::missing,TK::stale,true);std::wstring why;int writes=0;bool accepted=sc::repairUsing(true,image,stale,why,[&](auto const&){return stale;},[&](auto const&,auto const&){++writes;return E_FAIL;},[&](auto const&,auto const&){++writes;return E_FAIL;});T(!accepted&&!writes,"disabled stale task never silently enabled");}
 T(sc::hrMessage(E_ACCESSDENIED).find(L"80070005")!=std::wstring::npos,"Windows error includes correct real HRESULT");
 if(argc>1){CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);auto live=sc::read(image);std::printf("READ ONLY: run=%d task=%d mode=%d hr=0x%08lX\n",int(live.run.kind),int(live.task.kind),int(live.mode),(unsigned long)live.hr);T(live.mode==StartupCase::scheduled&&live.run.kind==RunKind::missing&&live.task.kind==TK::current,"live installed path exactly one enabled current scheduled task");CoUninitialize();}
 
 if(argc>2){
 std::wstring fixture=argv[2];const auto fake=fixture+L"\\TaskbarMonitor.exe";const auto old=fixture+L"\\TaskbarMonitor(7).exe";
 sc::Run entry;entry.kind=RunKind::owned;entry.hr=S_OK;entry.path=old;entry.raw=cmd(old);
 T(sc::backupRun(fake,entry)==S_OK,"real NTFS receipt created");
 T(sc::backupRun(fake,entry)==S_OK,"real NTFS exact receipt reused without rewriting");
 WIN32_FIND_DATAW data{};auto match=FindFirstFileW((fixture+L"\\TaskbarMonitor.startup-recovery-*.txt").c_str(),&data);
 T(match!=INVALID_HANDLE_VALUE,"receipt exists and is not an active registry value");
 if(match!=INVALID_HANDLE_VALUE){FindClose(match);const auto receipt=fixture+L"\\"+data.cFileName;
 HANDLE h=CreateFileW(receipt.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);
 T(h!=INVALID_HANDLE_VALUE,"QA opened only QA receipt");if(h!=INVALID_HANDLE_VALUE){T(sc::backupRun(fake,entry)==HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION),"busy backup cannot trigger removal");CloseHandle(h);}
 h=CreateFileW(receipt.c_str(),GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);
 if(h!=INVALID_HANDLE_VALUE){DWORD n{};wchar_t junk=L'X';WriteFile(h,&junk,sizeof(junk),&n,nullptr);CloseHandle(h);}
 T(sc::backupRun(fake,entry)==HRESULT_FROM_WIN32(ERROR_FILE_EXISTS),"changed receipt is not overwritten");
 }
 entry.kind=RunKind::foreign;T(sc::backupRun(fake,entry)==E_INVALIDARG,"never backs up a foreign startup entry");
 }
std::printf("PASS %d / %d\n",total-errors,total);return errors?1:0;
}
