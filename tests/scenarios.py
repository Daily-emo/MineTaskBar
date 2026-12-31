"""Compile the production startup transition and cleanup routines against in-memory Windows substitutes."""
from pathlib import Path
from tempfile import TemporaryDirectory
from subprocess import run
root=Path(__file__).resolve().parents[1]
def compile_test(body):
    with TemporaryDirectory() as tmp:
        exe=Path(tmp)/'check'
        run(['g++','-std=c++20','-Wall','-Wextra','-x','c++','-','-o',str(exe)],input=body,text=True,check=True)
        run([str(exe)],check=True)
s=(root/'src/ui/logon_settings.hpp').read_text()
compile_test(r'''
#include <string>
#include <cassert>
#include <cstdio>
using std::wcscmp;
#define FAILED(x) ((x)<0)
namespace tb::login_entry { bool elevated=true;bool high(){return elevated;} }
namespace tb::logon_task {
enum class Status { absent,ours,unexpected,unavailable };
static Status state=Status::absent;
static bool createOk=true,erase=true;
struct Task {
    int hr{};
    Status inspect(const std::wstring&){return state;}
    bool authorized(){return true;}
    bool create(const std::wstring&){
        assert(state==Status::absent);
        if(!createOk){hr=-1;return false;}
        state=Status::ours;return true;
    }
    bool remove(const std::wstring&){
        assert(state==Status::ours);
        if(!erase)return false;
        state=Status::absent;return true;
    }
};
}
constexpr int E_ACCESSDENIED=-1;
constexpr wchar_t Key[]=L"key";
'''+s[s.index('enum class State'):s.index('struct TestRegistry')]+r'''
State run=State::off;
bool writable=true;
State Registry(const std::wstring&,const wchar_t*){return run;}
bool WriteRun(State desired,const std::wstring&,const wchar_t*){
    assert(desired!=State::scheduled);
    if(writable)run=desired;
    return writable;
}
'''+s[s.index('using TaskState='):s.rfind('}')]+r'''
int main(){
    using namespace tb::logon_task;
    using S=State;
    const std::wstring image=L"Z:/anywhere/TaskbarMonitor.exe";
    auto check=[&](S want,bool ok,S final){
        std::wstring why;
        assert(Change(want,image,Key,why)==ok);
        assert(Get(image,Key)==final);
    };
    check(S::normal,true,S::normal);
    tb::login_entry::elevated=false;check(S::scheduled,false,S::normal);
    tb::login_entry::elevated=true;
    createOk=false;check(S::scheduled,false,S::normal);
    createOk=true;writable=false;check(S::scheduled,false,S::normal);
    writable=true;check(S::scheduled,true,S::scheduled);
    erase=false;check(S::admin,false,S::scheduled);
    erase=true;check(S::admin,true,S::admin);
    check(S::scheduled,true,S::scheduled);
    check(S::off,true,S::off);
    run=S::other;check(S::normal,true,S::normal);
    run=S::other;check(S::admin,true,S::admin);
    run=S::other;check(S::off,true,S::off);
    run=S::other;check(S::scheduled,true,S::scheduled);
    run=S::off;state=Status::unexpected;check(S::off,false,S::conflict);
    state=Status::unavailable;check(S::scheduled,false,S::failed);
    puts("PASS 15 simulated login configuration transitions");
}
''')
s=(root/'src/temperature/hawk.hpp').read_text()
compile_test(r'''
#include <cassert>
#include <cstdio>
using DWORD=unsigned;
struct SERVICE_STATUS{};
constexpr DWORD SERVICE_STOPPED=1,SERVICE_START_PENDING=2,SERVICE_STOP_PENDING=3,SERVICE_RUNNING=4,
  SERVICE_CONTROL_STOP=1,ERROR_SERVICE_NOT_ACTIVE=1062,ERROR_SERVICE_MARKED_FOR_DELETE=1072;
struct Test {
 bool clean_=true,serviceOwned_=true,stoppable=true,deletable=true,erased=false,retained=false;
 int tag{},*device_=&tag,*service_=&tag,*scm_=&tag,*sessionLease_=&tag;
 struct Stage{bool keep=false,deleted=false,ok=true;struct Parent{void reset(){}}parents;
   void retain(){keep=true;}bool finish(){if(!keep)deleted=true;return ok;}
 }stage_;
 DWORD state=SERVICE_RUNNING;
 DWORD serviceState(){return state;}
 bool waitState(DWORD desired,DWORD){state=desired;return true;}
 bool ControlService(int*,DWORD,SERVICE_STATUS*){assert(!device_);return stoppable;}
 bool DeleteService(int*){assert(state==SERVICE_STOPPED);return deletable;}
 void CloseHandle(int*){}void CloseServiceHandle(int*){}DWORD GetLastError(){return 5;}
'''+s[s.index(' void cleanup()'):s.index(' void fail(')]+r'''
};
int main(){
    Test t;t.cleanup();assert(t.clean_&&t.stage_.deleted&&!t.service_&&!t.sessionLease_);
    t.cleanup();assert(t.clean_);
    Test a;a.stoppable=false;a.cleanup();assert(!a.clean_&&a.stage_.keep&&!a.stage_.deleted);
    Test b;b.deletable=false;b.cleanup();assert(!b.clean_&&b.stage_.keep&&!b.stage_.deleted);
    Test c;c.state=SERVICE_START_PENDING;c.cleanup();assert(c.clean_&&c.stage_.deleted);
    Test d;d.state=SERVICE_STOP_PENDING;d.cleanup();assert(d.clean_&&d.stage_.deleted);
    Test e;e.serviceOwned_=false;e.service_=nullptr;e.cleanup();assert(e.clean_&&e.stage_.deleted);
    Test f;f.stage_.ok=false;f.cleanup();assert(!f.clean_);
    Test g;g.state=99;g.cleanup();assert(!g.clean_&&g.stage_.keep&&!g.stage_.deleted);
    puts("PASS 9 simulated cleanup cases");
}
''')
