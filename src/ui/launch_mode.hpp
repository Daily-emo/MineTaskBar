#pragma once
#include <string_view>
namespace tb::launch {
enum class Route {manual,normal,confirm,confirmed,confirmedLogon,scheduled,isolated,reject};
inline constexpr int TestAfterExit=71;
constexpr Route parse(std::wstring_view s){
    if(s.empty())return Route::manual;
    if(s==L"--logon-normal")return Route::normal;
    if(s==L"--logon-admin")return Route::confirm; // old HKCU entry
    if(s==L"--confirmed-admin")return Route::confirmed;
    if(s==L"--confirmed-logon")return Route::confirmedLogon;
    if(s==L"--scheduled-admin")return Route::scheduled;
    if(s==L"--verify-isolated")return Route::isolated;
    return Route::reject;
}
constexpr bool requiresHigh(Route r){
    return r==Route::scheduled||r==Route::confirmed||r==Route::confirmedLogon;
}
constexpr bool takeover(Route r,bool high){
    return high&&r!=Route::isolated&&r!=Route::normal&&r!=Route::reject;
}
}
