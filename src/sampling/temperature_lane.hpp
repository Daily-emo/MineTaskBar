#pragma once
#include "../core/temperature_deadline.hpp"
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>

namespace tb {
// One request at a time, no queue. Start before independent OS counters, and
// wait only the *remainder* of the existing per-frame budget. If a read misses
// its deadline, preserve its original request metadata and consume it once as
// a display-only late result. It can never become a new raw snapshot.
class SampleTemperatureLane {
    using Clock=std::chrono::steady_clock;
    using Tick=std::uint64_t;
    TemperatureSource& source_; bool pending_;
    std::thread thread_;std::mutex mx_;std::condition_variable cv_;
    bool closing_{},work_{},active_{};
    Tick request_{},done_{},consumed_{},minSeq_{};
    Tick requestStartMs_{},doneStartMs_{},thisSeq_{},thisStartMs_{};
    Clock::time_point limit_{},completedAt_{};
    Temperature result_{};
    std::optional<CompletedTemperature> previous_;
    static Tick asMs(Clock::time_point t) noexcept {
        return static_cast<Tick>(std::chrono::duration_cast<std::chrono::milliseconds>(t.time_since_epoch()).count());
    }
    void collectPrevious(Tick seq){
        if(done_ && done_<seq && done_>consumed_){
            consumed_=done_;
            if(done_>=minSeq_){
                const bool correct=result_.sequence==done_;
                previous_=CompletedTemperature{done_,doneStartMs_,correct?result_.status:TempStatus::Unavailable,correct?result_.cpu:0};
            }
        }
    }
    void run(){
        std::unique_lock lk(mx_);
        for(;;){
            cv_.wait(lk,[&]{return closing_||work_;});if(closing_)break;
            const auto seq=request_,start=requestStartMs_;work_=false;active_=true;
            lk.unlock();
            auto raw=source_.read(seq);
            const auto completed=Clock::now(); // Record I/O completion before waiting for the consumer.
            lk.lock();
            completedAt_=completed;
            active_=false;result_=raw;done_=seq;doneStartMs_=start;cv_.notify_all();
        }
    }
public:
    explicit SampleTemperatureLane(TemperatureSource& t):source_(t),pending_(!t.needsWorker()){
        if(!pending_)thread_=std::thread([this]{run();});
    }
    ~SampleTemperatureLane(){if(thread_.joinable()){{std::lock_guard lk(mx_);closing_=true;}cv_.notify_one();thread_.join();}}
    void begin(Tick seq,unsigned period,bool reset=false){
        const auto now=Clock::now();
        thisSeq_=seq;thisStartMs_=asMs(now);limit_=now+std::chrono::milliseconds(std::min(80u,std::max(1u,period/4)));
        previous_.reset();if(pending_)return;
        std::lock_guard lk(mx_);
        if(reset){
            minSeq_=seq;
            work_=false; // discard a queued pre-resume request; an active read keeps its old sequence
        }
        collectPrevious(seq);
        if(!work_&&!active_){request_=seq;requestStartMs_=thisStartMs_;work_=true;cv_.notify_one();}
    }
    TemperatureDelivery finish(){
        const auto seq=thisSeq_;
        TemperatureDelivery d;d.originMs=thisStartMs_;d.current.sequence=seq;d.current.status=TempStatus::Unavailable;d.deadlineMiss=true;
        if(pending_){d.current=source_.read(seq);d.deadlineMiss=false;return d;}
        std::unique_lock lk(mx_);
        if(request_==seq)cv_.wait_until(lk,limit_,[&]{return done_==seq;});
        collectPrevious(seq);
        // A slow system-counter read may have delayed finish() beyond the
        // deadline. Only an on-time completion can be a raw sample. Leave a
        // late one unconsumed for collectPrevious() on the next frame.
        if(done_==seq&&completedAt_<=limit_){
            consumed_=seq;
            const auto now=asMs(Clock::now());
            if(now>=doneStartMs_ && now-doneStartMs_<=thermal_frame::maxGapMs){
                if(result_.sequence==seq)d.current=result_;
                d.deadlineMiss=false;
            }
        }
        d.late=std::exchange(previous_,{});return d;
    }
    Temperature sample(Tick n,unsigned p){begin(n,p);return finish().current;}
};
} // namespace tb