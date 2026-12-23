#pragma once
#include <algorithm>
#include <string_view>

// The input is the executable image reported by Windows, never a user-supplied CWD.
namespace taskbar::driver_path {
inline constexpr std::wstring_view Name=L"HAWK.sys";
template<std::size_t N> constexpr bool BesideExe(wchar_t (&path)[N],std::size_t length) noexcept {
    if(length<4||length>=N||path[length]!=0)return false;
    const std::wstring_view exe(path,length);
    const auto drive=exe.front();
    if(!((drive>=L'A'&&drive<=L'Z')||(drive>=L'a'&&drive<=L'z'))||
        exe[1]!=L':'||exe[2]!=L'\\'||exe.find(L':',2)!=exe.npos||
        exe.find_first_of(L"/\"")!=exe.npos||exe.find(L'\0')!=exe.npos)return false;
    std::size_t from=3;
    for(;;){
        const auto slash=exe.find(L'\\',from);
        const auto part=exe.substr(from,slash-from);
        if(part.empty()||part.back()==L'.'||part.back()==L' ')return false;
        if(slash==exe.npos)break;
        from=slash+1;
    }
    if(from+Name.size()>=N)return false;
    std::copy(Name.begin(),Name.end(),path+from);
    path[from+Name.size()]=0;
    return true;
}
}
