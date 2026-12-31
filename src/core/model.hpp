#pragma once
#include "temperature_display.hpp"
#include "live_temperature.hpp"
#include "thermal_events.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <optional>
#include <string>
#include <vector>
namespace tb {
using u64=std::uint64_t; constexpr std::array<unsigned,6> rates{200,250,400,500,750,1000};
inline bool validPeriod(unsigned x){return std::find(rates.begin(),rates.end(),x)!=rates.end();}
struct Bytes{u64 up{},down{};};
struct Traffic { bool valid{};Bytes bytes{};double upRate{},downRate{}; };
struct CounterState {std::optional<Bytes> old;u64 key{},ms{};
 Traffic next(u64 id,Bytes now,u64 tick){Traffic out{}; if(old&&id&&id==key&&tick>ms&&tick-ms<=5000&&now.up>=old->up&&now.down>=old->down){out.valid=true;out.bytes={now.up-old->up,now.down-old->down};double dt=(tick-ms)/1000.;out.upRate=out.bytes.up/dt;out.downRate=out.bytes.down/dt;}old=now;ms=tick;key=id;return out;}void reset(){old.reset();}
};
inline std::wstring speed(double bps){wchar_t out[48]{};auto k=bps/1024.; if(k<10)swprintf(out,48,L"%.2f KB/s",k);else if(k<1000)swprintf(out,48,L"%.1f KB/s",k);else if(k<1024.*1000)swprintf(out,48,L"%.2f MB/s",k/1024);else swprintf(out,48,L"%.2f GB/s",k/(1024*1024));return out;}
struct Snapshot{u64 sequence{},at{}; Traffic traffic;std::optional<double>cpu,ram,ghz;Temperature temperature;TempFrameView temperatureView{};LiveTemperature evidence{};};
}
