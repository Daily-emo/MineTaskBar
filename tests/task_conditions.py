"""Run the real task invocation method against a minimal Win32 double.

The scheduled-task path/ACL gate has been removed: runNow must not inspect the
image path or filesystem. The test deliberately uses an unverified path.
"""
from pathlib import Path
import subprocess, tempfile
src=Path(__file__).resolve().parents[1]/'src'
task=(src/'ui/logon_task.hpp').read_text()
cpp=r'''
#include <string>
#include <cassert>
#include <cstdio>
using HRESULT=int;using TASK_STATE=int;
#define FAILED(h) ((h)<0)
#define HRESULT_FROM_WIN32(x) (-(x))
constexpr int TASK_STATE_READY=3,E_ACCESSDENIED=-5,ERROR_BUSY=170,S_OK=0,E_FAIL=-1;
template<class T>struct Ref { T* p{};T* operator->(){return p;} };
struct VARIANT{};
struct IRunningTask{};
struct IRegisteredTask{
    int state=TASK_STATE_READY,calls{};bool spawn=true;IRunningTask worker;
    HRESULT get_State(int* s){*s=state;return 0;}
    HRESULT Run(VARIANT,IRunningTask** out){++calls;if(spawn)*out=&worker;return 0;}
};
struct Folder {
    IRegisteredTask job;
    int GetTask(int,IRegisteredTask** out){*out=&job;return 0;}
};
struct Test {
    Folder source;Ref<Folder> folder{&source};
    struct Name{int b{};} name;
    HRESULT hr=-1;
    bool approved=true,owned=true;
    bool authorized(){if(!approved){hr=E_ACCESSDENIED;return false;}return true;}
    bool opened(){return true;}
    bool matches(IRegisteredTask*,const std::wstring&){return owned;}
'''
cpp+=task[task.index('    HRESULT runNow'):task.index('    bool create(')]
cpp+=r'''
};
int main(){
    Test t;auto& j=t.source.job;
    const std::wstring img=L"Z:/anywhere/TaskbarMonitor.exe";
    t.approved=false;assert(t.runNow(img)<0&&!j.calls);
    t.approved=true;t.owned=false;assert(t.runNow(img)<0&&!j.calls);t.owned=true;
    j.state=4;assert(t.runNow(img)<0&&!j.calls);j.state=3;
    j.spawn=false;assert(t.runNow(img)<0&&j.calls==1);
    j.spawn=true;assert(t.runNow(img)==0&&j.calls==2);
    puts("PASS 5 task invocation cases (simulated Win32)");
}
'''
with tempfile.TemporaryDirectory() as t:
    path=Path(t)/'check'
    subprocess.run(['g++','-std=c++20','-x','c++','-','-o',str(path)],input=cpp,text=True,check=True)
    subprocess.run([str(path)],check=True)
