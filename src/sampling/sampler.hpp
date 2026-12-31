#pragma once
#include "system_source.hpp"
#include "history_writer.hpp"
#include "temperature_lane.hpp"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>

namespace tb::sampling {
// Counters and Store are replaceable in isolated tests. Production uses the
// native sources directly, with no lifecycle or read calls on the UI thread.
template<class Counters,class Store>
class SamplingLoop {
    struct Options {
        unsigned period{},revision{};
        bool resumed{},cpuTime{},hardware{};
        u64 pinned{};
    } options_;
    std::mutex lifecycle_,controls_,frame_;
    std::condition_variable changed_;
    std::atomic_bool posted_{};
    bool stopping_{},sampledOk_{true};
    std::thread worker_;
    HWND receiver_;
    HistoryWriter<Store> history_;
    Snapshot live_;
    bool liveHardware_{};
    ThermalEvents thermal_;
    TemperatureSource& source_;

    bool waitUntil(Clock::time_point due,const Options& config,bool preserveResume){
        std::unique_lock lock(controls_);
        const bool interrupted=changed_.wait_until(lock,due,[&]{
            return stopping_||options_.revision!=config.revision;
        });
        if(interrupted&&preserveResume&&config.resumed)options_.resumed=true;
        return interrupted;
    }
    void publish(const Snapshot& sample,const Options& config){
        {
            std::lock_guard lock(frame_);
            live_=sample;
            liveHardware_=config.hardware;
            thermal_.update(sample.temperature,sample.at,time(nullptr),config.resumed||sample.sequence==1);
        }
        notifyFrame();
    }
    void notifyFrame()noexcept{
        if(receiver_&&!posted_.exchange(true)&&!PostMessageW(receiver_,WM_APP+1,0,0))posted_=false;
    }
    void loop(){
        Counters sys;
        SampleTemperatureLane temperatures(source_);
        TemperatureDisplayPolicy display;
        TemperatureDeadlineView deadline;
        LiveTemperature evidence;
        bool lastHardware=false;
        auto due=Clock::now(),primed=due;
        u64 sequence=0;
        for(;;){
            Options config;
            {
                std::lock_guard lock(controls_);
                if(stopping_)break;
                config=options_;
                options_.resumed=false;
            }
            if(config.resumed){sys.reset();display.reset();deadline.reset();evidence={};}
            if(!sequence||config.resumed||lastHardware!=config.hardware||Clock::now()-primed>std::chrono::seconds(3)){
                sys.prime(config.hardware);
                primed=Clock::now();
                lastHardware=config.hardware;
            }
            constexpr auto warmup=std::chrono::milliseconds(65);
            if(Clock::now()-primed<warmup){
                if(waitUntil(primed+warmup,config,true))continue;
                due=Clock::now();
            }
            sys.pinInterface(config.pinned);
            temperatures.begin(++sequence,config.period,config.resumed);
            auto sample=sys.read(sequence,config.cpuTime,config.hardware);
            primed=Clock::now();
            const auto delivery=temperatures.finish();
            {
                std::lock_guard lock(controls_);
                if(options_.resumed)continue; // discard an interval spanning suspend
            }
            sample.temperature=delivery.current;
            evidence.observe(sample.temperature,sample.sequence,sample.at);
            sample.evidence=evidence;
            const auto normal=display.update(sample.temperature,sample.sequence,sample.at);
            sample.temperatureView=deadline.apply(delivery,normal,nowMs());
            history_.observe(dateToday(),sample.traffic.valid?sample.traffic.bytes:Bytes{},sample.at);
            publish(sample,config);

            const auto period=std::chrono::milliseconds(config.period);
            due+=period;
            const auto now=Clock::now();
            if(due<=now)due=now+period; // skip missed frames instead of a burst of reads
            if(waitUntil(due,config,false))due=Clock::now();
        }
        // Producers have quiesced. Final I/O can overlap the temperature lane's
        // join, but the driver owner must still wait for stop() before closing.
        history_.requestStop();
    }
    template<class T> void change(T Options::*member,T value){
        {
            std::lock_guard lock(controls_);
            if(options_.*member==value)return;
            options_.*member=value;
            ++options_.revision;
        }
        changed_.notify_one();
    }
public:
    SamplingLoop(HWND receiver,unsigned period,TemperatureSource& source,Store store)
      :receiver_(receiver),history_(std::move(store),[this]{notifyFrame();}),source_(source){
        options_.period=validPeriod(period)?period:400;
    }
    ~SamplingLoop(){stop();}
    void start(){
        std::lock_guard life(lifecycle_);
        if(worker_.joinable())return;
        {std::lock_guard lock(controls_);stopping_=false;}
        posted_=false;
        sampledOk_=true;
        history_.start(nowMs());
        try{
            worker_=std::thread([this]{
                try{loop();}
                catch(...){sampledOk_=false;history_.requestStop();}
            });
        }catch(...){history_.stop();throw;}
    }
    void requestCheckpoint()noexcept{history_.checkpoint();}
    void requestStop()noexcept{
        {std::lock_guard lock(controls_);stopping_=true;}
        changed_.notify_one();
    }
    bool stop(){
        std::lock_guard life(lifecycle_);
        requestStop();
        if(worker_.joinable())worker_.join();
        return history_.stop()&&sampledOk_;
    }
    void setPeriod(unsigned rate){if(validPeriod(rate))change(&Options::period,rate);}
    void setCpuTimeMode(bool v){change(&Options::cpuTime,v);}
    void setHardwareMonitor(bool v){change(&Options::hardware,v);}
    void setInterface(u64 id){change(&Options::pinned,id);}
    void resume(){change(&Options::resumed,true);}
    Snapshot peek(ThermalEvents* events=nullptr,bool* mode=nullptr){
        std::lock_guard lock(frame_);
        posted_=false;
        if(mode)*mode=liveHardware_;
        if(events)*events=thermal_;
        return live_;
    }
    auto captureHistory(bool* ready=nullptr)const{return history_.capture(ready);}
    Rows rows(bool* ready=nullptr)const{return history_.rows(ready);}
    bool historyReady()const noexcept{return history_.ready();}
    ThermalEvents anomalies(){std::lock_guard lock(frame_);return thermal_;}
};
}

namespace tb {
class Sampler final: public sampling::SamplingLoop<sampling::SystemSource,Ledger> {
public:
    Sampler(HWND receiver,const std::wstring& dir,unsigned period,TemperatureSource& source)
        :SamplingLoop(receiver,period,source,Ledger(dir+L"\\history_traffic.dat")){}
};
}
