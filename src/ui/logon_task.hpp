#pragma once
#include "app_identity.hpp"
#include "login_entry.hpp"
#include <taskschd.h>
#include <oleauto.h>
#include <string_view>

// Current account only, using the interactive desktop. No password, command
// interpreter, supplied executable, or service account. Creation is opt-in.
namespace tb::logon_task {
template<class T> struct Ref {
    T* p{};
    Ref()=default;
    Ref(Ref const&)=delete;
    ~Ref(){if(p)p->Release();}
    T* operator->()const{return p;}
};
struct Text {
    BSTR b{};
    Text()=default;
    explicit Text(const wchar_t* s):b(SysAllocString(s)){}
    Text(Text const&)=delete;
    ~Text(){SysFreeString(b);}
};
inline std::wstring sid(){
    login_entry::detail::H token;
    alignas(void*) BYTE buf[sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE]{};
    DWORD bytes{};LPWSTR value{};
    if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token.v)||
       !GetTokenInformation(token.v,TokenUser,buf,sizeof buf,&bytes)||
       !ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buf)->User.Sid,&value))return {};
    std::wstring id=value;LocalFree(value);return id;
}
inline bool sameDesktop(){
    DWORD pid{};
    if(!GetShellWindow()||!GetWindowThreadProcessId(GetShellWindow(),&pid))return false;
    login_entry::detail::H shell{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid)};
    return shell.v && login_entry::detail::sameUserMedium(shell.v);
}
enum class Status { absent,ours,unexpected,unavailable };
struct Task {
    std::wstring user=sid();
    Text name{(identity::taskPrefix+user).c_str()};
    Ref<ITaskService> service;
    Ref<ITaskFolder> folder;
    HRESULT hr=E_FAIL;
    bool opened(){
        if(folder.p)return true;
        if(user.empty()||!name.b||service.p)return false;
        VARIANT empty{};Text root(L"\\");
        return root.b && SUCCEEDED(hr=CoCreateInstance(__uuidof(TaskScheduler),nullptr,CLSCTX_INPROC_SERVER,
                 IID_PPV_ARGS(&service.p))) &&
               SUCCEEDED(hr=service->Connect(empty,empty,empty,empty)) &&
               SUCCEEDED(hr=service->GetFolder(root.b,&folder.p));
    }
    bool matches(IRegisteredTask* t,const std::wstring& image){
        Ref<ITaskDefinition> def;
        Ref<IActionCollection> actions; Ref<IAction> a; Ref<IExecAction> exe;
        Ref<IPrincipal> principal;Ref<ITriggerCollection> triggers;Ref<ITrigger> tr;Ref<ILogonTrigger> logon;
        Text path,args,who,when,working;
        LONG total{};VARIANT_BOOL enabled{};TASK_RUNLEVEL_TYPE level{};TASK_LOGON_TYPE kind{};
        return SUCCEEDED(t->get_Enabled(&enabled))&&enabled&&SUCCEEDED(t->get_Definition(&def.p))&&
          SUCCEEDED(def->get_Principal(&principal.p))&&SUCCEEDED(principal->get_RunLevel(&level))&&level==TASK_RUNLEVEL_HIGHEST&&
          SUCCEEDED(principal->get_LogonType(&kind))&&kind==TASK_LOGON_INTERACTIVE_TOKEN&&
          SUCCEEDED(principal->get_UserId(&who.b))&&sameAccount(who.b)&&
          SUCCEEDED(def->get_Triggers(&triggers.p))&&SUCCEEDED(triggers->get_Count(&total))&&total==1&&
          SUCCEEDED(triggers->get_Item(1,&tr.p))&&SUCCEEDED(tr->QueryInterface(IID_PPV_ARGS(&logon.p)))&&
          SUCCEEDED(logon->get_Enabled(&enabled))&&enabled&&SUCCEEDED(logon->get_UserId(&when.b))&&sameAccount(when.b)&&
          SUCCEEDED(def->get_Actions(&actions.p))&&SUCCEEDED(actions->get_Count(&total))&&total==1&&
          SUCCEEDED(actions->get_Item(1,&a.p))&&SUCCEEDED(a->QueryInterface(IID_PPV_ARGS(&exe.p)))&&
          SUCCEEDED(exe->get_Path(&path.b))&&path.b&&!_wcsicmp(path.b,image.c_str())&&
          SUCCEEDED(exe->get_WorkingDirectory(&working.b))&&working.b&&
          !_wcsicmp(working.b,image.substr(0,image.rfind(L'\\')).c_str())&&
          SUCCEEDED(exe->get_Arguments(&args.b))&&args.b&&std::wstring_view(args.b)==L"--scheduled-admin";
    }
    bool sameAccount(const wchar_t* id){
        if(!id||!*id)return false;
        if(user==id)return true;
        alignas(void*) BYTE buf[SECURITY_MAX_SID_SIZE];DWORD size=sizeof buf,chars=256;
        wchar_t domain[256];SID_NAME_USE use{};LPWSTR value{};
        if(!LookupAccountNameW(nullptr,id,buf,&size,domain,&chars,&use)||use!=SidTypeUser||
           !ConvertSidToStringSidW(buf,&value))return false;
        const bool ok=user==value;LocalFree(value);return ok;
    }
    Status inspect(const std::wstring& image){
        if(!opened())return Status::unavailable;
        Ref<IRegisteredTask> entry;
        hr=folder->GetTask(name.b,&entry.p);
        if(hr==HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)||hr==HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND))return Status::absent;
        if(FAILED(hr)||!entry.p)return Status::unavailable;
        return matches(entry.p,image)?Status::ours:Status::unexpected;
    }
    bool remove(const std::wstring& image){
        return login_entry::high() && inspect(image)==Status::ours && SUCCEEDED(hr=folder->DeleteTask(name.b,0));
    }
    bool authorized(){
        if(!login_entry::high()||!sameDesktop()){hr=E_ACCESSDENIED;return false;}
        return true;
    }
    // Only an already elevated, interactive instance may request this test.
    // Never run a different action, a different directory, or a supplied command.
    HRESULT runNow(const std::wstring& image){
        if(!authorized()||!opened())return hr;
        Ref<IRegisteredTask> task;
        hr=folder->GetTask(name.b,&task.p);
        if(FAILED(hr))return hr;
        if(!task.p||!matches(task.p,image))return E_ACCESSDENIED;
        TASK_STATE state{};
        if(FAILED(hr=task->get_State(&state)))return hr;
        if(state!=TASK_STATE_READY)return HRESULT_FROM_WIN32(ERROR_BUSY);
        Ref<IRunningTask> started;VARIANT empty{};
        hr=task->Run(empty,&started.p);
        return FAILED(hr)?hr:started.p?S_OK:E_FAIL;
    }
    bool create(const std::wstring& image){
        if(!authorized()||inspect(image)!=Status::absent)return false;
        Ref<ITaskDefinition> def;Ref<IPrincipal> principal;Ref<ITaskSettings> settings;
        Ref<ITriggerCollection> triggers;Ref<ITrigger> tr;Ref<ILogonTrigger> logon;
        Ref<IActionCollection> actions;Ref<IAction> a;Ref<IExecAction> exe;
        Text id(user.c_str()),path(image.c_str()),args(L"--scheduled-admin"),
             dir(image.substr(0,image.rfind(L'\\')).c_str()),limit(L"PT0S");
        if(!id.b||!path.b||!args.b||!dir.b||!limit.b)return false;
        auto ok=[&](HRESULT value){hr=value;return SUCCEEDED(hr);};
        if(!ok(service->NewTask(0,&def.p))||!ok(def->get_Principal(&principal.p))||
           !ok(principal->put_UserId(id.b))||!ok(principal->put_LogonType(TASK_LOGON_INTERACTIVE_TOKEN))||
           !ok(principal->put_RunLevel(TASK_RUNLEVEL_HIGHEST))||!ok(def->get_Settings(&settings.p))||
           !ok(settings->put_AllowDemandStart(VARIANT_TRUE))||
           !ok(settings->put_DisallowStartIfOnBatteries(VARIANT_FALSE))||
           !ok(settings->put_StopIfGoingOnBatteries(VARIANT_FALSE))||
           !ok(settings->put_ExecutionTimeLimit(limit.b))||!ok(settings->put_MultipleInstances(TASK_INSTANCES_IGNORE_NEW))||
           !ok(def->get_Triggers(&triggers.p))||!ok(triggers->Create(TASK_TRIGGER_LOGON,&tr.p))||
           !ok(tr->QueryInterface(IID_PPV_ARGS(&logon.p)))||!ok(logon->put_UserId(id.b))||
           !ok(def->get_Actions(&actions.p))||!ok(actions->Create(TASK_ACTION_EXEC,&a.p))||
           !ok(a->QueryInterface(IID_PPV_ARGS(&exe.p)))||!ok(exe->put_Path(path.b))||
           !ok(exe->put_WorkingDirectory(dir.b))||!ok(exe->put_Arguments(args.b)))return false;
        VARIANT account{},empty{};account.vt=VT_BSTR;account.bstrVal=id.b;
        Ref<IRegisteredTask> entry;
        if(!ok(folder->RegisterTaskDefinition(name.b,def.p,TASK_CREATE,account,empty,
               TASK_LOGON_INTERACTIVE_TOKEN,empty,&entry.p)))return false;
        if(entry.p&&matches(entry.p,image)&&inspect(image)==Status::ours)return true;
        // TASK_CREATE succeeded in this call. Roll back only the just-created name.
        hr=folder->DeleteTask(name.b,0);if(SUCCEEDED(hr))hr=E_FAIL;
        return false;
    }
};
}
