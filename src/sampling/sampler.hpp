#pragma once
#include "system_source.hpp"
#include "../storage/ledger.hpp"
#include <mutex>
#include <condition_variable>
#include <thread>
#include <utility>
#include <atomic>

#include "temperature_lane.hpp"
namespace tb {
class Sampler{
 std::mutex mu,data;std::condition_variable cv;std::atomic_bool posted{};bool stopping{},resumed{},cpuTime{},hardware{};unsigned period,revision{};u64 pinned{};
 std::thread worker;HWND receiver;Ledger ledger;Snapshot live;Rows history;ThermalEvents thermal;TemperatureSource& source;
 void loop(){
  sampling::SystemSource sys;SampleTemperatureLane temperatures(source);TemperatureDisplayPolicy tempView;TemperatureDeadlineView deadlineView;LiveTemperature evidence;ledger.load();
  auto due=sampling::Clock::now();u64 lastSave=sampling::nowMs(),seq=0;{std::lock_guard lk(data);history=ledger.rows;}
  for(;;){
   unsigned rate,ver;bool reset,useTime,useHardware;u64 nic;
   {std::lock_guard lk(mu);if(stopping)break;rate=period;ver=revision;reset=std::exchange(resumed,false);useTime=cpuTime;useHardware=hardware;nic=pinned;}
   if(reset){sys.reset();tempView.reset();deadlineView.reset();evidence={};}sys.pinInterface(nic);
   temperatures.begin(++seq,rate,reset);auto s=sys.read(seq,useTime,useHardware);auto delivery=temperatures.finish();s.temperature=delivery.current;
   evidence.observe(s.temperature,s.sequence,s.at);s.evidence=evidence;
   s.temperatureView=deadlineView.apply(delivery,tempView.update(s.temperature,s.sequence,s.at),sampling::nowMs());
   auto today=dateToday();if(s.traffic.valid)ledger.add(today,s.traffic.bytes);
   bool committed=false;if(s.at-lastSave>=30000){auto pending=ledger.dirty;committed=ledger.flush(false)&&pending&&!ledger.dirty;lastSave=s.at;}
   {std::lock_guard lk(data);live=s;thermal.update(s.temperature,s.at,time(nullptr),reset||seq==1);if(committed)history=ledger.rows;
    else if(auto i=ledger.rows.find(today);i!=ledger.rows.end())history[today]=i->second;}
   if(receiver&&!posted.exchange(true)&&!PostMessageW(receiver,WM_APP+1,0,0))posted=false;
   due+=std::chrono::milliseconds(rate);auto now=sampling::Clock::now();if(due<=now)due=now+std::chrono::milliseconds(rate);
   std::unique_lock lk(mu);if(cv.wait_until(lk,due,[&]{return stopping||revision!=ver;})){if(stopping)break;due=sampling::Clock::now();}
  }
  ledger.flush(true);
 }
 public:
 Sampler(HWND recv,const std::wstring& dir,unsigned r,TemperatureSource& t):period(validPeriod(r)?r:400),receiver(recv),ledger(dir+L"\\history_traffic.dat"),source(t){}
 ~Sampler(){stop();}
 void start(){std::lock_guard lk(mu);if(worker.joinable())return;stopping=false;worker=std::thread([this]{loop();});}
 void stop(){{std::lock_guard lk(mu);stopping=true;}cv.notify_one();if(worker.joinable())worker.join();}
 void setPeriod(unsigned r){if(!validPeriod(r))return;{std::lock_guard lk(mu);if(r==period)return;period=r;++revision;}cv.notify_one();}
 void setCpuTimeMode(bool v){{std::lock_guard lk(mu);if(cpuTime==v)return;cpuTime=v;++revision;}cv.notify_one();}
 void setHardwareMonitor(bool v){{std::lock_guard lk(mu);if(hardware==v)return;hardware=v;++revision;}cv.notify_one();}
 void setInterface(u64 v){{std::lock_guard lk(mu);if(pinned==v)return;pinned=v;++revision;}cv.notify_one();}
 void resume(){{std::lock_guard lk(mu);resumed=true;++revision;}cv.notify_one();}
 Snapshot peek(ThermalEvents* events=nullptr){std::lock_guard lk(data);posted=false;if(events)*events=thermal;return live;}Rows rows(){std::lock_guard lk(data);return history;}
 ThermalEvents anomalies(){std::lock_guard lk(data);return thermal;}
};
}
