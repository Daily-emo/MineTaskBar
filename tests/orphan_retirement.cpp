#include <windows.h>
#include <winsvc.h>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <cassert>
#include "../src/temperature/legacy_session_identity.hpp"
struct Test {
 static constexpr wchar_t ServiceName[]=L"TaskbarMonitorHawk", ServiceDisplay[]=L"TaskbarMonitor HAWK temperature session";
 static inline bool legacyOn=false,fileMatches=true,deadOwner=true;
 static inline const wchar_t *legacyText=L"TaskbarMonitor HAWK temperature session [TM1:0000A390:01DD92D5CC29B5F8:37E40503:00010000000C7E9A]";
 bool verifiedLegacyClose(const wchar_t* s)const {tb::session_recovery::Mark m{};return tb::session_recovery::parse(s,m)&&m.volume==0x37E40503&&m.index==0x00010000000C7E9Aull&&fileMatches&&deadOwner;}
 struct St {const wchar_t* image=L"D:\\proof\\HAWK.sys";}stage_;
 struct State{bool absent,denied,badName,badPath,badType,badMode,dep,foreignDep,group,busy,refuse,stopTimeout,deleteFails,pendingForever,borrow,stopAccepted,deleted,alreadyDeleting,disappeared;DWORD state;int stopCalls,deleteCalls,openProbes;ULONGLONG ms;};
 static State w;
 static void reset(){w={};w.state=SERVICE_RUNNING;}
 static SC_HANDLE OpenSCManagerW(void*,void*,DWORD){return (SC_HANDLE)1;}
 static SC_HANDLE OpenServiceW(SC_HANDLE,const wchar_t* name,DWORD access){assert(!wcscmp(name,ServiceName));if(w.denied){SetLastError(ERROR_ACCESS_DENIED);return nullptr;}
 if(w.alreadyDeleting||w.deleted){++w.openProbes; if(w.pendingForever||w.openProbes<3){SetLastError(ERROR_SERVICE_MARKED_FOR_DELETE);return nullptr;}w.disappeared=true;SetLastError(ERROR_SERVICE_DOES_NOT_EXIST);return nullptr;}
 if(w.absent){SetLastError(ERROR_SERVICE_DOES_NOT_EXIST);return nullptr;}return (SC_HANDLE)2;}
 static BOOL CloseServiceHandle(SC_HANDLE){return TRUE;}
 static BOOL QueryServiceConfigW(SC_HANDLE,QUERY_SERVICE_CONFIGW*c,DWORD,DWORD*){c->dwServiceType=w.badType?SERVICE_FILE_SYSTEM_DRIVER:SERVICE_KERNEL_DRIVER;c->dwStartType=w.badMode?SERVICE_AUTO_START:SERVICE_DEMAND_START;c->lpBinaryPathName=const_cast<wchar_t*>(w.badPath?L"D:\\other\\HAWK.sys":L"\\??\\D:\\proof\\HAWK.sys");c->lpDisplayName=const_cast<wchar_t*>(w.badName?L"Another tool":legacyOn?legacyText:w.borrow?BorrowedDisplay:ServiceDisplay);c->lpDependencies=w.foreignDep?const_cast<wchar_t*>(L"Other"):nullptr;c->lpLoadOrderGroup=w.group?const_cast<wchar_t*>(L"group"):nullptr;return TRUE;}
 static BOOL EnumDependentServicesW(SC_HANDLE,DWORD,void*,DWORD,DWORD*,DWORD*c){*c=w.dep?1:0;return !w.dep;}
 static BOOL QueryServiceStatus(SC_HANDLE,SERVICE_STATUS*s){if(w.stopAccepted&&!w.stopTimeout&&w.ms>=50)w.state=SERVICE_STOPPED;s->dwCurrentState=w.state;s->dwServiceType=SERVICE_KERNEL_DRIVER;s->dwControlsAccepted=w.busy?0:SERVICE_ACCEPT_STOP;return TRUE;}
 static BOOL ControlService(SC_HANDLE,DWORD code,SERVICE_STATUS*){assert(code==SERVICE_CONTROL_STOP);++w.stopCalls;if(w.refuse){SetLastError(ERROR_BUSY);return FALSE;}w.stopAccepted=true;return TRUE;}
 static BOOL DeleteService(SC_HANDLE){++w.deleteCalls;assert(w.state==SERVICE_STOPPED);if(w.deleteFails){SetLastError(ERROR_ACCESS_DENIED);return FALSE;}w.deleted=true;return TRUE;}
 static ULONGLONG GetTickCount64(){return w.ms;}static void Sleep(DWORD n){w.ms+=n;if(w.state==SERVICE_STOP_PENDING&&!w.stopTimeout)w.state=SERVICE_STOPPED;}
 #include "../src/temperature/orphan_retirement.inc"
};
Test::State Test::w{};
int main(){Test t;auto &w=Test::w;bool own=false;int checks=0;
auto ck=[&](bool b,const char*l){++checks;if(!b){std::fprintf(stderr,"FAIL %s\n",l);std::exit(1);}};
auto run=[&](){own=true;return t.recoverRegistration(own);};
Test::reset();ck(run()&&own&&w.stopCalls==1&&w.deleteCalls==1&&w.disappeared,"running orphan stopped then removed; initial RUNNING during pending ack tolerated");
Test::reset();w.borrow=true;ck(run()&&!own&&w.disappeared,"borrowed file kept");
Test::reset();w.absent=true;ck(run()&&!own&&!w.stopCalls&&!w.deleteCalls,"absent: no mutations");
Test::reset();w.state=SERVICE_STOPPED;ck(run()&&own&&!w.stopCalls&&w.deleteCalls==1,"already stopped");
Test::reset();w.state=SERVICE_STOP_PENDING;ck(run()&&own&&!w.stopCalls&&w.deleteCalls==1,"already stopping");
Test::reset();w.state=SERVICE_START_PENDING;ck(!run()&&!w.deleteCalls&&!w.stopCalls,"starting not claimed");
auto refuse=[&](bool Test::State::*x,const char*label){Test::reset();w.*x=true;ck(!run()&&!w.deleteCalls&&!w.stopCalls,label);};
refuse(&Test::State::badName,"wrong name");refuse(&Test::State::badType,"wrong type");refuse(&Test::State::badMode,"wrong mode");refuse(&Test::State::badPath,"wrong path");refuse(&Test::State::dep,"active dependents");refuse(&Test::State::foreignDep,"dependency config");refuse(&Test::State::group,"load group");refuse(&Test::State::busy,"not stoppable");refuse(&Test::State::denied,"missing rights");
Test::reset();w.refuse=true;ck(!run()&&w.stopCalls==1&&!w.deleteCalls,"busy driver not force unloaded");
Test::reset();w.stopTimeout=true;ck(!run()&&w.ms<=6025&&!w.deleteCalls,"timeout bounded");
Test::reset();w.deleteFails=true;ck(!run()&&w.state==SERVICE_STOPPED&&!own,"delete refused not reported done");
Test::reset();w.pendingForever=true;ck(!run()&&w.ms<=2100&&!own,"marked for deletion not absence");
Test::reset();w.alreadyDeleting=true;ck(run()&&!own&&w.disappeared&&!w.stopCalls&&!w.deleteCalls,"old delete pending cleared once");
Test::reset();w.alreadyDeleting=w.pendingForever=true;ck(!run()&&w.ms==2000&&!w.stopCalls&&!w.deleteCalls,"old pending bounded");
Test::reset();Test::legacyOn=true;ck(run()&&own&&w.stopCalls==1&&w.deleteCalls==1,"proven legacy marker accepted for removal");
Test::reset();Test::fileMatches=false;ck(!run()&&!w.deleteCalls&&!w.stopCalls,"legacy wrong file not touched");Test::fileMatches=true;
Test::reset();Test::deadOwner=false;ck(!run()&&!w.deleteCalls&&!w.stopCalls,"still active owner not touched");Test::deadOwner=true;
Test::reset();Test::legacyText=L"TaskbarMonitor HAWK temperature session [TM1:wrong]";ck(!run()&&!w.stopCalls&&!w.deleteCalls,"fake prefix not accepted");
Test::reset();Test::legacyOn=false;own=true;ck(!t.recoverRegistration(own,true)&&!w.stopCalls&&!w.deleteCalls&&!own,"untrusted old image cannot claim plain service");
Test::reset();w.borrow=true;ck(!t.recoverRegistration(own,true)&&!w.stopCalls&&!w.deleteCalls,"untrusted old image cannot claim borrowed service");
Test::reset();w.absent=true;own=true;ck(t.recoverRegistration(own,true)&&!own&&!w.stopCalls&&!w.deleteCalls,"no service never gives ownership to retire-only file");
Test::reset();Test::legacyOn=true;Test::legacyText=L"TaskbarMonitor HAWK temperature session [TM1:0000A390:01DD92D5CC29B5F8:37E40503:00010000000C7E9A]";ck(t.recoverRegistration(own,true)&&own&&w.disappeared,"retirement-only can remove only a verified stale marker");
std::printf("PASS %d orphan SCM cases\n",checks);}
