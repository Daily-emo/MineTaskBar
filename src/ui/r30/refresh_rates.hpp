#pragma once
#include <array>
#include <cstdint>
namespace taskbar::refresh_rate {
struct Choice { unsigned ms, wire; const wchar_t* label; };
// Wire identifiers are stable and distinct from ComboBox indices.
// Legacy v1 wire identifiers 3 (2 s) and 4 (5 s) are retired, never reassigned.
inline constexpr std::array<Choice,6> Choices{{
    {200,5,L"200 ms"},{250,6,L"250 ms"},{400,1,L"400 ms"},
    {500,7,L"500 ms"},{750,8,L"750 ms"},{1000,2,L"1 s"}
}};
inline constexpr unsigned DefaultMs=1000, MaxMs=Choices.back().ms;
inline constexpr unsigned Selection(unsigned ms) noexcept {
    for(const auto& c:Choices)if(c.ms==ms)return c.wire;
    return 0;
}
inline constexpr unsigned Interval(unsigned id) noexcept {
    for(const auto& c:Choices)if(c.wire==id)return c.ms;
    return 0;
}
inline constexpr unsigned FromStored(unsigned ms) noexcept {
    return Selection(ms)?ms:DefaultMs;
}
static_assert(Selection(400)==1&&Selection(1000)==2&&Interval(3)==0&&Interval(4)==0);
static_assert([]{
    for(unsigned i=0;i<Choices.size();++i){
        const auto& c=Choices[i];
        if(!c.ms||!c.wire||c.wire>255||Interval(Selection(c.ms))!=c.ms||(i&&Choices[i-1].ms>=c.ms))return false;
    }
    return Selection(DefaultMs)!=0;
}());
}
