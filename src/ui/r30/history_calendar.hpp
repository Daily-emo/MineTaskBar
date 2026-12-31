#pragma once
#include <chrono>
#include <cstdint>

namespace taskbar::history_calendar {
inline constexpr auto Start(int ym){
    using namespace std::chrono;
    return year{ym/100}/month{unsigned(ym%100)}/day{1};
}
inline constexpr int Shift(int ym,int by){
    const auto next=Start(ym)+std::chrono::months{by};
    return int(next.year())*100+unsigned(next.month());
}
inline constexpr int DayAt(int ym,int slot){
    using namespace std::chrono;
    const auto start=Start(ym);
    const int first=weekday{sys_days{start}}.iso_encoding()-1;
    const int last=int(unsigned((start.year()/start.month()/std::chrono::last).day()));
    const int day=slot-first+1;
    return day>=1&&day<=last?ym*100+day:0;
}
inline constexpr unsigned Band(uint64_t bytes){
    constexpr uint64_t G=1ull<<30;
    return bytes<G?0:bytes<10*G?1:bytes<100*G?2:bytes<1024*G?3:4;
}
}
