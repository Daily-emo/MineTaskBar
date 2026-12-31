"""Run the real task/Run-entry transition code against a deterministic store."""
from pathlib import Path
import subprocess,tempfile
base=Path(__file__).resolve().parents[1]
code=(base/'src/ui/logon_settings.hpp').read_text()
tests=(base/'tests/scenarios.py').read_text()
mock=tests.split("compile_test(r'''",1)[1].split("'''+s[s.index('enum class State')",1)[0]
mock+=code[code.index('enum class State'):code.index('struct TestRegistry')]
mock+='''
static State stored=State::off;
static bool actuallyWrites=true;
State Registry(const std::wstring&,const wchar_t*){return stored;}
bool WriteRun(State desired,const std::wstring&,const wchar_t*){
    if(actuallyWrites)stored=desired;
    return true;
}
'''
mock+=code[code.index('using TaskState='):code.rfind('}')]
mock+='''
int main(){
    using namespace tb::logon_task;
    using S=State;
    int failures=0;
    const std::wstring image=L"Z:/anywhere/TaskbarMonitor.exe";
    auto scenario=[&](const char* name,S original,Status task,bool writing,S desired,bool expected){
        stored=original;state=task;actuallyWrites=writing;
        std::wstring why;
        bool accepted=Change(desired,image,Key,why);
        bool ok=accepted==expected && (!accepted || Get(image,Key)==desired)
           && (accepted || (stored==original && state==task));
        printf("%s %s\\n",ok?"PASS":"FAIL",name);
        if(!ok)failures++;
    };
    scenario("already registered task accepted without path check",S::off,Status::ours,true,S::scheduled,true);
    scenario("old Run entry remains after write",S::admin,Status::absent,false,S::scheduled,false);
    scenario("old Run entry remains when disabling",S::admin,Status::absent,false,S::off,false);
    scenario("readback confirms actual scheduled mode",S::admin,Status::absent,true,S::scheduled,true);
    scenario("duplicate entries can be disabled",S::admin,Status::ours,true,S::off,true);
    scenario("existing task can be removed without path check",S::off,Status::ours,true,S::off,true);
    scenario("other Run entry can be replaced",S::other,Status::absent,true,S::normal,true);
    scenario("other Run entry can be disabled",S::other,Status::absent,true,S::off,true);
    return failures;
}
'''
with tempfile.TemporaryDirectory() as temp:
    exe=Path(temp)/'run'
    subprocess.run(['g++','-std=c++20','-x','c++','-','-o',str(exe)],text=True,input=mock,check=True)
    raise SystemExit(subprocess.run([str(exe)]).returncode)
