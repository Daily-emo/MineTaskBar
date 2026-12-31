#include <winsock2.h>
#include <windows.h>
#include <intrin.h>
#include "ui/platform.hpp"
#include "sampling/sampler.hpp"
#include "ui/launch_mode.hpp"
#include "ui/r30/desktop.hpp"
#include <shlobj.h>

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR arg,int){
    using namespace tb;
    using launch::Route;
    namespace startup=taskbar::logon;
    const std::wstring_view args=arg?arg:L"";
    std::optional<update::Resume> resume;
    try{
        // Update handoff uses inherited handles and fixed local paths, never a URL or file supplied by the caller.
        if(args.starts_with(update::applyFlag))
            return update::apply(args.substr(std::size(update::applyFlag)-1));
        if(args.starts_with(update::finishFlag))
            resume.emplace(update::Resume::accept(args.substr(std::size(update::finishFlag)-1)));
    }catch(...){return 9;}
    auto route=resume?Route::normal:launch::parse(args);
    if(route==Route::reject)return 2;
    const bool high=login_entry::high();
    if(launch::requiresHigh(route)&&!high){
        MessageBoxW(nullptr,L"此启动入口缺少管理员令牌，已停止。请检查计划任务的账户与权限。",L"TaskBar",MB_ICONWARNING);
        return 5;
    }
    if(route==Route::manual&&!high){
        const auto image=startup::Image();
        wchar_t current[32768]{};DWORD bytes=sizeof current;
        // Preserve the previous, unqualified Run entry as a normal login.
        if(!image.empty()&&RegGetValueW(HKEY_CURRENT_USER,startup::Key,startup::Value,
           RRF_RT_REG_SZ,nullptr,current,&bytes)==ERROR_SUCCESS&&L"\""+image+L"\""==current){
            route=Route::normal;
            startup::WriteRun(startup::State::normal,image,startup::Key);
        }else if(login_entry::request())return 0;
    }
    // Confirm before the first HWND/driver/mutex. Cancellation never starts a
    // second low-privilege dashboard on a requested administrator login.
    if(route==Route::confirm&&!high){
        if(startup::Registry(startup::Image(),startup::Key)!=startup::State::admin||
           !login_entry::osConsentConfigured()){
            MessageBoxW(nullptr,L"登录授权条件未满足，未启动测温。",L"TaskBar",MB_ICONWARNING);
            return 5;
        }
        if(login_entry::request(true))return 0;
        const auto reason=GetLastError();
        if(reason!=ERROR_CANCELLED){
            const auto msg=L"登录授权未完成，Win32 "+std::to_wstring(reason);
            MessageBoxW(nullptr,msg.c_str(),L"TaskBar",MB_ICONWARNING);
        }
        return 6;
    }
    const auto tag=route==Route::isolated?L"Local\\DailyEmo.TaskBar.Greenfield.Acceptance":
                                          L"Local\\DailyEmo.TaskBar.Greenfield.010";
    login_entry::detail::H single{login_entry::take(tag,launch::takeover(route,high))};
    if(!single.v)return launch::requiresHigh(route)||route==Route::confirm?7:0;
    int result=0;
    try{
        Settings preferences(exeDir());
        Framework framework;W::check_hresult(framework.open());
        W::init_apartment(W::apartment_type::single_threaded);
        if(route!=Route::isolated)taskbar::startup_cleanup::onLaunch(startup::Image());
        {
            auto d=UI::Dispatching::DispatcherQueueController::CreateOnCurrentThread();
            auto app=W::make<App>();
            auto manager=H::WindowsXamlManager::InitializeForCurrentThread();
            auto res=X::Application::Current().Resources();
            res.MergedDictionaries().Append(C::XamlControlsResources());
            {
                taskbar::Desktop desktop(instance,std::move(preferences));
                result=desktop.Run([](void* context){
                    if(!context)return;
                    auto& previous=*static_cast<update::Resume*>(context);
                    if(!previous.acknowledge())return;
                    // The old process and its files are independent of the new
                    // UI. If cleanup cannot be dispatched, preserve the backup.
                    try{
                        (void)background::DispatchBackground({},[work=std::move(previous)]{
                            work.cleanupAfterWorker();
                        });
                    }catch(...){}
                },resume?&*resume:nullptr);
            }
            manager.Close();d.ShutdownQueue();
        }
        // A test must release HAWK and the singleton before Task Scheduler
        // starts a new copy. Never count a successful Run() call as a sample.
        if(result==launch::TestAfterExit){
            CloseHandle(single.v);single.v=nullptr;
            logon_task::Task job;
            const auto hr=job.runNow(startup::Image());
            result=FAILED(hr)?10:0;
            if(FAILED(hr)){
                wchar_t text[160]{};
                swprintf(text,160,L"未能试跑管理员任务 (0x%08lX)。可以手动重新打开 TaskBar。",static_cast<unsigned long>(hr));
                MessageBoxW(nullptr,text,L"TaskBar",MB_ICONWARNING);
            }
        }
        W::uninit_apartment();
    }catch(W::hresult_error const& x){
        auto msg=L"无法启动原生界面，请确认已安装 x64 Windows App Runtime 1.8。\n"+std::wstring(x.message());
        MessageBoxW(nullptr,msg.c_str(),L"TaskbarMonitor",MB_ICONERROR);result=3;
    }catch(...){result=4;}
    return result;
}
