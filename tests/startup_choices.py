"""Exercise the two UI choices against production state mapping and transition logic, with RAM-only system substitutes."""
from pathlib import Path
import subprocess,re,tempfile,os,sys
root=Path(__file__).resolve().parents[1];q=Path(os.environ.get('TASKBAR_SELECTOR_QA',str(root/'qa/startup-selector-20261223')))
win=(root/'src/ui/r30/desktop.hpp').read_text('utf-8')
begin=win.index('C::ComboBox boot;');end=win.index('C::ComboBox rate;',begin);ui=win[begin:end]
assert re.search(r'for\(auto label:\{L"关闭",L"管理员启动"\}\)',ui)
assert ui.index('boot.SelectedIndex(selection(registration));') < ui.index('boot.SelectionChanged(') < ui.index('logon::Change(')
assert '普通启动' not in ui and '登录时确认' not in ui and ui.count('logon::Change(')==1
select=re.search(r'const auto selection=\[\]\(logon::State state\)\{(.*?)\};',ui,re.S)[1].replace('logon::','')
desired=re.search(r'const auto desired=([^;]+);',ui)[1].replace('logon::','')
guard=re.search(r'if\((index<0\|\|index>1)\)return;',ui)[1]
settings=(root/'src/ui/logon_settings.hpp').read_text('utf-8')
scenarios=(root/'tests/scenarios.py').read_text('utf-8')
common=scenarios.split("compile_test(r'''",1)[1].split("'''+s[s.index('enum class State')",1)[0]
common+=settings[settings.index('enum class State'):settings.index('struct TestRegistry')]
common+="""
State run=State::off;static int writes=0;bool writable=true;
State Registry(const std::wstring&,const wchar_t*){return run;}
bool WriteRun(State desired,const std::wstring&,const wchar_t*){++writes;if(writable)run=desired;return writable;}
"""
common+=settings[settings.index('using TaskState='):settings.rfind('}')]
common+=f'int selection(State state){{{select}}}\n'
common+=f'bool selectIndex(int index){{if({guard})return false;std::wstring why;return Change({desired},L"test",Key,why);}}\n'
common+=r'''
int main(){
 using S=State;using T=tb::logon_task::Status;using namespace tb::logon_task;
 int checks=0;
 auto ok=[&](bool x){++checks;if(!x){printf("FAIL: check %d\n",checks);exit(2);}};
 for(auto s:{S::normal,S::admin,S::legacy,S::other,S::conflict,S::failed})ok(selection(s)==-1);
 ok(selection(S::scheduled)==1);ok(selection(S::off)==0);
 for(auto prior:{S::normal,S::admin}){
  run=prior;state=T::absent;writes=0;
  ok(selection(Get(L"test",Key))==-1&&run==prior&&state==T::absent&&writes==0);
  for(int i:{-1,2,3})ok(!selectIndex(i)&&writes==0&&state==T::absent&&run==prior);
  tb::login_entry::elevated=false;ok(!selectIndex(1)&&writes==0&&state==T::absent&&run==prior);
  ok(selectIndex(0)&&run==S::off&&state==T::absent);tb::login_entry::elevated=true;
 }
 run=S::off;state=T::absent;ok(selectIndex(1)&&run==S::off&&state==T::ours&&selection(Get(L"test",Key))==1);
 ok(selectIndex(0)&&run==S::off&&state==T::absent&&selection(Get(L"test",Key))==0);
 createOk=false;ok(!selectIndex(1)&&state==T::absent&&run==S::off);createOk=true;
 state=T::unexpected;writes=0;ok(!selectIndex(1)&&writes==0&&state==T::unexpected);
 state=T::unavailable;ok(!selectIndex(0)&&writes==0&&state==T::unavailable);
 printf("%d mock assertions passed; no Windows registration backend linked.\n",checks);
}
'''
import shutil
zig=os.environ.get('ZIG') or shutil.which('zig')
if not zig: raise SystemExit('Set ZIG or add zig to PATH')
env={**os.environ,'ZIG_GLOBAL_CACHE_DIR':os.environ.get('ZIG_GLOBAL_CACHE_DIR',str(q/'zig-global')),'ZIG_LOCAL_CACHE_DIR':str(q/'zig-cache'),'TEMP':str(q),'TMP':str(q)}
source=q/'startup-choices.cpp';exe=q/'startup-choices.exe';source.write_text(common,'utf-8')
subprocess.run([zig,'c++','-target','x86_64-windows-gnu','-std=c++20','-Os',source,'-o',exe],env=env,check=True)
subprocess.run([exe],check=True)
