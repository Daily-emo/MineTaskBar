#include "../logon_settings.hpp"
#pragma once
// Presentation-shaped data only. All acquisition and durable history belong to new modules.
#include <shlobj.h>
#include <chrono>
#include <vector>
#include <utility>
#include <optional>
#include <cstdio>
#include "../../storage/settings.hpp"
#include "../memory_action.hpp"
namespace taskbar{
using Bytes=uint64_t;using Clock=std::chrono::steady_clock;
struct Traffic{Bytes upload{},download{},undirected{};bool operator==(const Traffic&)const=default;};
inline void AddTraffic(Traffic&a,Traffic b){a.upload+=b.upload;a.download+=b.download;a.undirected+=b.undirected;}
inline Bytes Total(Traffic a){return a.upload+a.download+a.undirected;}
inline int Today(){return int(tb::dateToday());}
inline std::wstring DateText(int d){wchar_t b[24];swprintf(b,24,L"%04d/%02d/%02d",d/10000,d/100%100,d%100);return b;}
inline std::wstring Amount(Bytes n){const wchar_t*unit=L"B";double v=n;for(auto u:{L"KB",L"MB",L"GB",L"TB"}){if(v<1024)break;v/=1024;unit=u;}wchar_t b[48]{};if(n<1024)swprintf(b,48,L"%llu B",(unsigned long long)n);else swprintf(b,48,L"%.2f %ls",v,unit);return b;}
inline bool IsPermittedApp(const std::wstring&p){auto i=p.find_last_of(L'.');if(i==p.npos||(_wcsicmp(p.c_str()+i,L".exe")&&_wcsicmp(p.c_str()+i,L".lnk")))return false;auto attr=GetFileAttributesW(p.c_str());return attr!=INVALID_FILE_ATTRIBUTES&&!(attr&FILE_ATTRIBUTE_DIRECTORY);}
inline std::wstring ResolvedApplication(const std::wstring& name){return tb::memory_action::builtin(name)?std::wstring{L"内存清理"}:name;}
struct ViewState{int refresh{400};bool cpuFirstThread{};std::wstring app;std::map<int,Traffic>traffic;};
namespace thermal_events{struct Event{uint64_t utcFileTime{};int peakMilli{},maxSpreadMilli{-1};tb::EpisodeKind kind{};bool operator==(const Event&)const=default;};inline constexpr size_t Capacity=5;}
struct ViewJournal{struct List{size_t count{};std::array<thermal_events::Event,5>items{};bool operator==(const List&)const=default;} list;
 auto const& Rows()const{return list;}bool Loading()const{return false;}bool ReadFailed()const{return false;}bool WriteFailed()const{return false;}
 bool Set(const tb::ThermalEvents& e){List next;next.count=std::min<size_t>(5,e.recent.size());for(size_t i=0;i<next.count;++i){auto&n=e.recent[i];next.items[i]={(uint64_t(n.started)+11644473600ull)*10000000ull,int(std::round(n.peak*1000)),n.spread?int(std::round(*n.spread*1000)):-1,n.kind};}if(next==list)return false;list=next;return true;}};
}
