#pragma once
#include "logon_task.hpp"
namespace taskbar::logon {
inline constexpr wchar_t Key[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"; inline constexpr auto& Value=tb::identity::runValue;
enum class State{off,normal,admin,scheduled,legacy,other,conflict,failed};
struct TestRegistry{bool owned{};std::wstring path;explicit TestRegistry(bool){}};
inline std::wstring Image(){wchar_t b[32768];auto n=GetModuleFileNameW(nullptr,b,32768);return n&&n<32768?std::wstring(b,n):L"";}
inline std::wstring Command(const std::wstring&i,State s){if(i.empty()||i.find(L'"')!=i.npos)return {};auto cmd=L"\""+i+L"\""+(s==State::admin?L" --logon-admin":L" --logon-normal");return cmd.size()<260?cmd:std::wstring{};}
inline State Registry(const std::wstring&i,const wchar_t*key){wchar_t b[32768]{};DWORD bytes=sizeof(b);auto e=RegGetValueW(HKEY_CURRENT_USER,key,Value,RRF_RT_REG_SZ,nullptr,b,&bytes);if(e==ERROR_FILE_NOT_FOUND)return State::off;if(e!=ERROR_SUCCESS)return State::failed;if(!*b||i.empty())return State::other;if(Command(i,State::normal)==b||L"\""+i+L"\""==b)return State::normal;if(Command(i,State::admin)==b)return State::admin;return State::other;}
inline bool WriteRun(State desired,const std::wstring&i,const wchar_t*k){auto old=Registry(i,k);if(desired==State::scheduled)return false;if(old==State::off&&desired==State::off)return true;if(old==State::failed||old==State::conflict)return false;HKEY h{};if(RegCreateKeyExW(HKEY_CURRENT_USER,k,0,nullptr,0,KEY_SET_VALUE,nullptr,&h,nullptr)!=ERROR_SUCCESS)return false;LSTATUS ec{};if(desired==State::off){ec=RegDeleteValueW(h,Value);if(ec==ERROR_FILE_NOT_FOUND)ec=0;}else{auto cmd=Command(i,desired);if(cmd.empty()){RegCloseKey(h);return false;}ec=RegSetValueExW(h,Value,0,REG_SZ,(BYTE*)cmd.c_str(),DWORD((cmd.size()+1)*2));}RegCloseKey(h);return !ec;}

using TaskState=tb::logon_task::Status;
inline State Get(const std::wstring& image,const wchar_t* key){
    const auto run=Registry(image,key);
    if(wcscmp(key,Key))return run;
    tb::logon_task::Task task;
    switch(task.inspect(image)){
    case TaskState::ours:return run==State::off?State::scheduled:State::conflict;
    case TaskState::unexpected:return State::conflict;
    case TaskState::unavailable:return State::failed;
    default:return run;
    }
}
inline bool Change(State desired,const std::wstring& image,const wchar_t* key,std::wstring& why){
    if(wcscmp(key,Key))return desired!=State::scheduled && WriteRun(desired,image,key);
    const auto old=Registry(image,key);
    if(old==State::failed||image.empty()){why=L"启动项无法读取，未修改。";return false;}
    tb::logon_task::Task task;
    const auto previous=task.inspect(image);
    if(previous==TaskState::unavailable||previous==TaskState::unexpected){why=L"无法确认计划任务归属，未修改。";return false;}
    const bool existing=previous==TaskState::ours;
    if((existing||desired==State::scheduled)&&!tb::login_entry::high()){
        why=L"请先用当前账户以管理员身份启动，再更改计划任务。";return false;
    }
    if(desired==State::scheduled){
        if(existing?!task.authorized():!task.create(image)){
            if(task.hr==E_ACCESSDENIED)why=L"请使用当前桌面账户的管理员身份，并检查任务权限。";
            else if(FAILED(task.hr))why=L"计划任务未创建，HRESULT "+std::to_wstring(task.hr);
            else why=L"请使用当前桌面账户的管理员身份设置。";
            return false;
        }
        if(WriteRun(State::off,image,key)&&Get(image,key)==State::scheduled)return true;
        const bool undone=existing||task.remove(image);
        const bool restored=Registry(image,key)==old||(WriteRun(old,image,key)&&Registry(image,key)==old);
        why=undone&&restored?L"启动配置回读不一致，已回滚。":L"启动项回滚未完成，请检查任务计划程序。";
        return false;
    }
    if(!WriteRun(desired,image,key)||Registry(image,key)!=desired){
        why=L"登录启动项写入后未能确认，未删除已有计划任务。";
        return false;
    }
    if(existing&&!task.remove(image)){
        why=WriteRun(old,image,key)?L"未能删除管理员任务，原设置已保留。":L"启动方式回滚失败，请检查任务计划程序。";
        return false;
    }
    if(Get(image,key)!=desired){why=L"Windows 启动配置回读不一致，请重新打开设置检查。";return false;}
    return true;
}
}
