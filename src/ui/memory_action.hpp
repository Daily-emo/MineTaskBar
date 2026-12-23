#pragma once
#include <windows.h>
#include <commctrl.h>
#include <sddl.h>
#include <atomic>
#include <string>
#include <cwchar>
#include "../cleaner/engine.h"
namespace tb::memory_action {
// Historical no-override Settings token; an explicit absolute same-name EXE stays external.
inline bool builtin(const std::wstring& value) noexcept {return !_wcsicmp(value.c_str(),L"RamCleaner.exe");}
class Job {
    HANDLE worker_{};
    std::atomic<bool> stopping_{false};
    static HRESULT CALLBACK dialogEvent(HWND w,UINT m,WPARAM elapsed,LPARAM,LONG_PTR data) noexcept{
        if(m==TDN_CREATED){
            // Affect only this window's non-client frame; keep the content's TD_INFORMATION_ICON.
            SetWindowLongPtrW(w,GWL_EXSTYLE,GetWindowLongPtrW(w,GWL_EXSTYLE)|WS_EX_DLGMODALFRAME);
            SendMessageW(w,WM_SETICON,ICON_BIG,0);SendMessageW(w,WM_SETICON,ICON_SMALL,0);
            SetWindowPos(w,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
        }
        if(m==TDN_TIMER&&(elapsed>=3000||reinterpret_cast<Job*>(data)->stopping_.load()))
            SendMessageW(w,TDM_CLICK_BUTTON,IDOK,0);
        return S_OK;
    }
    void showResult(long long delta) noexcept{
        // Same result semantics as RamCleaner: system available memory net change, never a negative amount.
        auto bytes=delta>0?static_cast<unsigned long long>(delta):0;
        auto rounded=[bytes](unsigned long long unit){return (bytes/unit)*100+(bytes%unit*100+unit/2)/unit;};
        constexpr unsigned long long mb=1024*1024;auto unit=L"MB";auto amount=rounded(mb);
        if(amount>=102400){unit=L"GB";amount=rounded(mb*1024);}
        wchar_t text[100]{};auto rem=static_cast<unsigned>(amount%100);
        if(!rem)std::swprintf(text,100,L"释放内存 %llu %ls",amount/100,unit);
        else if(!(rem%10))std::swprintf(text,100,L"释放内存 %llu.%u %ls",amount/100,rem/10,unit);
        else std::swprintf(text,100,L"释放内存 %llu.%02u %ls",amount/100,rem,unit);
        // Activate the v6 common-controls manifest only on this worker, not for the existing WinUI shell.
        wchar_t path[32768]{};const auto n=GetModuleFileNameW(nullptr,path,32768);if(!n||n>=32768)return;
        ACTCTXW a{sizeof(a)};a.lpSource=path;a.dwFlags=ACTCTX_FLAG_RESOURCE_NAME_VALID;a.lpResourceName=MAKEINTRESOURCEW(2);
        auto act=CreateActCtxW(&a);if(act==INVALID_HANDLE_VALUE)return;
        ULONG_PTR cookie{};if(ActivateActCtx(act,&cookie)){
            auto lib=LoadLibraryExW(L"comctl32.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
            if(lib){auto show=reinterpret_cast<decltype(&TaskDialogIndirect)>(GetProcAddress(lib,"TaskDialogIndirect"));
                if(show&&!stopping_.load()){
                    TASKDIALOG_BUTTON button{IDOK,L"确定"};TASKDIALOGCONFIG d{sizeof(d)};
                    d.dwFlags=TDF_CALLBACK_TIMER|TDF_ALLOW_DIALOG_CANCELLATION;d.pszWindowTitle=L"内存清理";
                    d.pszMainIcon=TD_INFORMATION_ICON;d.pszContent=text;d.cButtons=1;d.pButtons=&button;d.nDefaultButton=IDOK;
                    d.pfCallback=dialogEvent;d.lpCallbackData=reinterpret_cast<LONG_PTR>(this);
                    show(&d,nullptr,nullptr,nullptr);
                }FreeLibrary(lib);
            }DeactivateActCtx(0,cookie);
        }ReleaseActCtx(act);
    }
    void run() noexcept {
        if(stopping_.load())return;
        // The same cross-session mutex as the independent app. Hold through its result dialog.
        SECURITY_ATTRIBUTES attrs{sizeof(attrs)};if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;;0x00100000;;;SY)(A;;0x00100000;;;BA)",SDDL_REVISION_1,&attrs.lpSecurityDescriptor,nullptr))return;
        SetLastError(ERROR_SUCCESS);
        auto mutex=CreateMutexExW(&attrs,L"Global\\MemoryCleaner-{61D5A2A3-4BEC-4BB8-AC39-E9515257AB3C}",0,SYNCHRONIZE);
        auto err=GetLastError();LocalFree(attrs.lpSecurityDescriptor);
        if(!mutex)return;
        if(err!=ERROR_ALREADY_EXISTS&&!stopping_.load()){
            long long delta{};int valid{};(void)tb_cleaner_run(&delta,&valid);
            if(valid&&!stopping_.load())showResult(delta);
        }CloseHandle(mutex);
    }
public:
    Job()=default;Job(const Job&)=delete;Job& operator=(const Job&)=delete;
    // The shell dispatches on its UI thread; worker lifetime is independent from its message pump.
    void start() noexcept {
        if(stopping_.load())return;
        if(worker_){if(WaitForSingleObject(worker_,0)!=WAIT_OBJECT_0)return;CloseHandle(worker_);worker_=nullptr;}
        worker_=CreateThread(nullptr,0,[](LPVOID p)->DWORD{static_cast<Job*>(p)->run();return 0;},this,0,nullptr);
    }
    ~Job(){stopping_.store(true);if(worker_){WaitForSingleObject(worker_,INFINITE);CloseHandle(worker_);}}
};
}
