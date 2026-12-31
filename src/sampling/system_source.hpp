#pragma once
#include <winsock2.h>
#include <windows.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <algorithm>
#include <chrono>
#include <optional>
#include <vector>
#include "../core/model.hpp"
#include "tm_cpu_load.hpp"

namespace tb::sampling {
using Clock=std::chrono::steady_clock;
// steady_clock avoids GetTickCount64's usual 10-16 ms granularity at 200 ms.
inline u64 nowMs(){return u64(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count());}
inline u64 fileTicks(FILETIME f){return (u64(f.dwHighDateTime)<<32)|f.dwLowDateTime;}

struct NicCandidate{u64 luid;Bytes octets;bool up,filter,loopback;};
inline bool betterNic(const NicCandidate& n,const NicCandidate& old,u64 preferred){
 if(!n.luid||!n.up||n.loopback||n.filter)return false;
 if(!old.luid)return true;
 // Compare 65-bit sums, without signed or unsigned wrap.
 auto v=n.octets.up+n.octets.down, w=old.octets.up+old.octets.down;
 bool carry=v<n.octets.up,oldCarry=w<old.octets.up;
 if(carry!=oldCarry)return carry;
 if(v!=w)return v>w;
 if(n.luid==preferred||old.luid==preferred)return n.luid==preferred;
 return n.luid<old.luid;
}
class Network {
 CounterState baseline;u64 active{},probeAt{},pinned{};
 void choose(u64 tick){
  probeAt=tick;PMIB_IF_TABLE2 table{};if(GetIfTable2Ex(MibIfTableNormal,&table)!=NO_ERROR)return;
  NicCandidate best{};
  for(ULONG i=0;i<table->NumEntries;++i){auto& r=table->Table[i];NicCandidate n{r.InterfaceLuid.Value,{r.OutOctets,r.InOctets},
   r.OperStatus==IfOperStatusUp,bool(r.InterfaceAndOperStatusFlags.FilterInterface),r.Type==IF_TYPE_SOFTWARE_LOOPBACK};
   if(betterNic(n,best,active))best=n;
  }FreeMibTable(table);
  if(active!=best.luid){baseline.reset();active=best.luid;}
 }
 public:
 void reset(){active=probeAt=0;baseline.reset();}
 void pin(u64 luid){if(luid!=pinned){pinned=luid;reset();}}
 u64 id()const{return active;}
 Traffic sample(u64 tick){
  // T's auto policy is one operational adapter with the largest byte total.
  // Never add virtual/filter duplicates; a pinned interface is read directly.
  if(pinned)active=pinned;
  else if(!probeAt||tick-probeAt>=(active?30000u:1500u))choose(tick);
  if(!active){baseline.reset();return {};}
  MIB_IF_ROW2 row{};row.InterfaceLuid.Value=active;
  if(GetIfEntry2(&row)!=NO_ERROR||row.OperStatus!=IfOperStatusUp){
   if(!pinned){active=0;}baseline.reset();return {};
  }
  return baseline.next(active,{row.OutOctets,row.InOctets},nowMs());
 }
};
class CpuTimes {
 bool warm{};u64 oldTotal{},oldIdle{};
 public:void reset(){warm=false;}
 std::optional<double> next(u64 kt,u64 ut,u64 idle){
  auto total=kt+ut;std::optional<double> value;
  if(warm&&total>oldTotal&&idle>=oldIdle&&idle-oldIdle<=total-oldTotal){
   auto elapsed=total-oldTotal;value=double(unsigned(100.0*double(elapsed-(idle-oldIdle))/double(elapsed)));
  }
  warm=true;oldTotal=total;oldIdle=idle;return value;
 }
 std::optional<double> sample(){FILETIME idle{},k{},u{};if(!GetSystemTimes(&idle,&k,&u)){reset();return {};}return next(fileTicks(k),fileTicks(u),fileTicks(idle));}
};
// TrafficMonitor V1.86: max(MaxMhz) * "% Processor Performance" / 100.
inline double nominalGHz(){
 struct PowerInfo{ULONG number,maxMHz,currentMHz,limit,maxIdle,currentIdle;};
 using Query=LONG(WINAPI*)(int,void*,ULONG,void*,ULONG);
 auto dll=LoadLibraryExW(L"powrprof.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);if(!dll)return 0;
 auto q=reinterpret_cast<Query>(GetProcAddress(dll,"CallNtPowerInformation"));SYSTEM_INFO si{};GetSystemInfo(&si);
 std::vector<PowerInfo> entries(std::max<DWORD>(si.dwNumberOfProcessors,1));ULONG peak=0;
 if(q&&q(11,nullptr,0,entries.data(),ULONG(entries.size()*sizeof(PowerInfo)))==0)
  for(auto& e:entries)peak=std::max(peak,e.maxMHz);
 FreeLibrary(dll);return double(peak)/1000.;
}
inline std::optional<double> pdhValue(PDH_HCOUNTER c){
 PDH_FMT_COUNTERVALUE v{};if(!c||PdhGetFormattedCounterValue(c,PDH_FMT_DOUBLE,nullptr,&v)!=ERROR_SUCCESS||
 (v.CStatus!=PDH_CSTATUS_VALID_DATA&&v.CStatus!=PDH_CSTATUS_NEW_DATA)||!std::isfinite(v.doubleValue)||v.doubleValue<0)return {};return v.doubleValue;
}
class SystemSource {
 Network network;CpuTimes times;taskbar::tm_cpu::Sampler hardwareLoad{};bool wasHardware{};PDH_HQUERY query{};PDH_HCOUNTER utility{},performance{};double nominal{};bool pdhWarm{};
 u64 retryAt{},lastRead{};
 bool opened_{};
 void openCounters(bool hardware){
  opened_=true;
  if(query)PdhCloseQuery(query);
  utility=nullptr;performance=nullptr;query=nullptr;pdhWarm=false;
  nominal=nominalGHz();retryAt=nowMs()+10000;

  if(PdhOpenQueryW(nullptr,0,&query)==ERROR_SUCCESS){
   if(!hardware)PdhAddEnglishCounterW(query,L"\\Processor Information(_Total)\\% Processor Utility",0,&utility);
   PdhAddEnglishCounterW(query,L"\\Processor Information(_Total)\\% Processor Performance",0,&performance);
  }
 }
 bool sampleHardware(bool hardware,Snapshot& frame){
  if(!hardware)return false;
  if(hardwareLoad.index==-2)hardwareLoad.index=taskbar::tm_cpu::SelectProcessor();
  taskbar::tm_cpu::Counters counters{};
  if(hardwareLoad.index>=0&&taskbar::tm_cpu::Read(counters)){
   const int value=hardwareLoad.rate.Observe(counters,hardwareLoad.index);
   if(value>=0){frame.cpu=double(value);return true;}
  }
  return false;
 }
 public:
 SystemSource()=default;
 // Prime interval-based counters on the worker only. No network bytes are consumed.
 void prime(bool hardware){
  if(!opened_||hardware!=wasHardware)openCounters(hardware);
  times.reset();
  if(!hardware)times.sample();
  hardwareLoad.Reset();Snapshot discarded{};
  sampleHardware(hardware,discarded);wasHardware=hardware;
  pdhWarm=query&&PdhCollectQueryData(query)==ERROR_SUCCESS;
  lastRead=nowMs();
 }
 SystemSource(const SystemSource&)=delete;~SystemSource(){if(query)PdhCloseQuery(query);}
 void reset(){network.reset();times.reset();pdhWarm=false;hardwareLoad.Reset();lastRead=0;}
 u64 networkId()const{return network.id();}
 void pinInterface(u64 id){network.pin(id);}
 Snapshot read(u64 seq,bool useCpuTime=false,bool hardware=false){
  if(!lastRead||hardware!=wasHardware||nowMs()-lastRead>3000)prime(hardware);
  Snapshot s{};s.sequence=seq;s.at=nowMs();lastRead=s.at;
  auto fallback=hardware?std::optional<double>{}:times.sample();
  sampleHardware(hardware,s);
  MEMORYSTATUSEX m{sizeof(m)};if(GlobalMemoryStatusEx(&m))s.ram=double(m.dwMemoryLoad);
  bool ready=query&&PdhCollectQueryData(query)==ERROR_SUCCESS;
  if(ready&&pdhWarm){
   if(!useCpuTime&&!hardware)if(auto val=pdhValue(utility))s.cpu=double(int(std::min(100.,*val)));
   if(auto val=pdhValue(performance);val&&*val>0&&nominal>0)s.ghz=nominal*(*val)/100.;
  }pdhWarm=ready;
  if(!hardware&&!s.cpu)s.cpu=fallback;
  if(s.at>=retryAt&&(!s.ghz||(hardware&&hardwareLoad.index<0))){
   if(hardwareLoad.index<0)hardwareLoad.Reset();
   if(!s.ghz)openCounters(hardware);
   retryAt=nowMs()+10000;
  }
  s.traffic=network.sample(nowMs());
  return s;
 }
};
} // namespace tb::sampling
