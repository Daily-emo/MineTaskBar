#pragma once
#include <windows.h>
#include <shellapi.h>
#include <string>
namespace tb::login_entry {
inline bool high() noexcept {
    HANDLE t{};if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&t))return false;
    TOKEN_ELEVATION e{};DWORD n{};auto ok=GetTokenInformation(t,TokenElevation,&e,sizeof(e),&n);CloseHandle(t);
    return ok&&e.TokenIsElevated;
}
// Only automatic logon requests are gated. Explicit manual launch/Run as administrator retains OS semantics.
inline bool osConsentConfigured() noexcept {
    constexpr auto key=L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System";
    DWORD lua=0,bytes=sizeof(DWORD);
    if(RegGetValueW(HKEY_LOCAL_MACHINE,key,L"EnableLUA",RRF_RT_REG_DWORD,nullptr,&lua,&bytes)!=ERROR_SUCCESS||lua!=1)return false;
    HANDLE token{};if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token))return false;
    TOKEN_ELEVATION_TYPE type{};const bool ok=GetTokenInformation(token,TokenElevationType,&type,sizeof(type),&bytes);
    CloseHandle(token);if(!ok||type!=TokenElevationTypeLimited)return false; // No automatic alternate-account takeover.
    DWORD behavior=0;bytes=sizeof(behavior);
    return RegGetValueW(HKEY_LOCAL_MACHINE,key,L"ConsentPromptBehaviorAdmin",RRF_RT_REG_DWORD,nullptr,&behavior,&bytes)==ERROR_SUCCESS &&
        behavior>=1 && behavior<=5; // TaskbarMonitor is not a Windows system binary. 0 would elevate without any user.
}
inline bool request(bool login=false) noexcept {
    wchar_t image[32768]{};DWORD n=GetModuleFileNameW(nullptr,image,_countof(image));if(!n||n>=_countof(image))return false;
    SHELLEXECUTEINFOW e{sizeof(e)};e.fMask=SEE_MASK_FLAG_NO_UI|SEE_MASK_NOASYNC;e.lpVerb=L"runas";e.lpFile=image;
    e.lpParameters=login?L"--confirmed-logon":L"--confirmed-admin";e.nShow=SW_SHOWNORMAL;
    return !!ShellExecuteExW(&e);
}
namespace detail {
struct H { HANDLE v{}; ~H(){if(v)CloseHandle(v);} };
inline bool sameUserMedium(HANDLE process) noexcept{
    H theirs,self;if(!OpenProcessToken(process,TOKEN_QUERY,&theirs.v)||!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&self.v))return false;
    alignas(void*) BYTE a[sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE],b[sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE];
    TOKEN_ELEVATION e{};DWORD n{};
    return GetTokenInformation(theirs.v,TokenElevation,&e,sizeof(e),&n)&&!e.TokenIsElevated&&
        GetTokenInformation(theirs.v,TokenUser,a,sizeof(a),&n)&&GetTokenInformation(self.v,TokenUser,b,sizeof(b),&n)&&
        EqualSid(reinterpret_cast<TOKEN_USER*>(a)->User.Sid,reinterpret_cast<TOKEN_USER*>(b)->User.Sid);
}
struct Search {const wchar_t* self;DWORD session;HWND found{};HANDLE process{};};
inline BOOL CALLBACK match(HWND hwnd,LPARAM raw){
    auto& s=*reinterpret_cast<Search*>(raw);wchar_t cls[100]{},title[128]{};
    if(!GetClassNameW(hwnd,cls,100)||wcscmp(cls,L"DailyEmo.TaskBar.Native.Host.010")||
       !GetWindowTextW(hwnd,title,128)||wcscmp(title,L"Daily-emo TaskBar Controller"))return TRUE;
    DWORD pid{},session{};GetWindowThreadProcessId(hwnd,&pid);if(!pid||!ProcessIdToSessionId(pid,&session)||session!=s.session)return TRUE;
    H proc{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid)};if(!proc.v)return TRUE;
    wchar_t image[32768]{};DWORD n=_countof(image);if(!QueryFullProcessImageNameW(proc.v,0,image,&n)||
        _wcsicmp(image,s.self)||!sameUserMedium(proc.v))return TRUE;
    s.found=hwnd;s.process=proc.v;proc.v=nullptr;return FALSE;
}
inline HANDLE obtain(const wchar_t* key) noexcept{
    HANDLE h=CreateMutexW(nullptr,FALSE,key);if(!h)return nullptr;
    if(GetLastError()!=ERROR_ALREADY_EXISTS)return h;CloseHandle(h);return nullptr;
}
}
inline HANDLE take(const wchar_t* key,bool handoff) noexcept{
    if(auto h=detail::obtain(key))return h;
    if(!handoff)return nullptr;
    wchar_t image[32768]{};auto n=GetModuleFileNameW(nullptr,image,_countof(image));DWORD session{};
    if(!n||n>=_countof(image)||!ProcessIdToSessionId(GetCurrentProcessId(),&session))return nullptr;
    detail::Search s{image,session};
    // The low-instance mutex can exist before WinUI has created its controller.
    for(unsigned attempt=0;attempt<40;++attempt){
        EnumWindows(detail::match,reinterpret_cast<LPARAM>(&s));
        if(s.process)break;
        if(auto h=detail::obtain(key))return h;
        Sleep(50);
    }
    detail::H old{s.process};
    if(!old.v||!s.found||!PostMessageW(s.found,WM_CLOSE,0,0))return nullptr;
    // The old app flushes its own records and releases the mutex on normal shutdown. Never terminate it.
    return WaitForSingleObject(old.v,8000)==WAIT_OBJECT_0?detail::obtain(key):nullptr;
}
}
