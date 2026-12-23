#pragma once
#include "temperature_display.hpp"

namespace tb {
struct CompletedTemperature {
    std::uint64_t sequence{}, originMs{};
    TempStatus status{TempStatus::Unavailable};
    double cpu{};
};
struct TemperatureDelivery {
    Temperature current{}; // only the result of this exact frame; never an older result
    std::uint64_t originMs{};
    bool deadlineMiss{};
    std::optional<CompletedTemperature> late;
};

// One producer; presentation only. Use the *request start*, not UI repaint
// time or even I/O completion, as the conservative bound on measurement age.
class TemperatureDeadlineView {
    using Tick=std::uint64_t;
    std::optional<CompletedTemperature> lastGood_;
    std::optional<TempViewState> hard_;
    std::optional<Tick> firstMissingAt_;
    Tick observedSeq_{},lastUiAt_{};
    unsigned failed_{};
    static bool ageOK(Tick start,Tick now) noexcept {
        return now>=start && now-start<=thermal_frame::maxGapMs;
    }
    static bool valid(const CompletedTemperature& x) noexcept {
        return x.sequence && x.status==TempStatus::Valid && std::isfinite(x.cpu);
    }
    // Count only newly completed observations, in request order. Timer
    // wakeups/repainting/simultaneous late and current delivery are not errors.
    void observe(const CompletedTemperature& a) noexcept {
        if(!a.sequence || a.sequence<=observedSeq_)return;
        observedSeq_=a.sequence;
        if(valid(a)){lastGood_=a;failed_=0;hard_.reset();firstMissingAt_.reset();return;}
        if(a.status==TempStatus::PermissionDenied || a.status==TempStatus::NotIntegrated){
            hard_=a.status==TempStatus::PermissionDenied?TempViewState::PermissionDenied:TempViewState::NotIntegrated;
            lastGood_.reset();failed_=2;return;
        }
        hard_.reset();if(failed_<2)++failed_;
    }
public:
    void reset() noexcept { *this=TemperatureDeadlineView{}; }
    TempFrameView apply(const TemperatureDelivery& d,const TempFrameView& normal,Tick now) noexcept {
        if(now<lastUiAt_)reset();
        lastUiAt_=now;
        const auto& r=d.current;
        if(d.late && d.late->sequence<r.sequence)observe(*d.late);
        if(!d.deadlineMiss){
            const CompletedTemperature a{r.sequence,d.originMs,r.status,r.cpu};
            const bool newObservation=a.sequence>observedSeq_;
            observe(a);
            if(newObservation && valid(a) && ageOK(a.originMs,now) && normal.state==TempViewState::Fresh)
                return normal;
        }
        if(hard_)return {*hard_,{},false};
        if(!firstMissingAt_)firstMissingAt_=now;
        if(failed_>=2)return {TempViewState::Unavailable,{},false};
        if(lastGood_){
            if(ageOK(lastGood_->originMs,now))return {TempViewState::Held,lastGood_->cpu,false};
            return {TempViewState::Unavailable,{},false};
        }
        // No fabricated initial reading. With no successful observation, keep
        // the original two-miss startup behavior plus an absolute timeout.
        if(!ageOK(*firstMissingAt_,now) || normal.state==TempViewState::Unavailable)
            return {TempViewState::Unavailable,{},false};
        return {TempViewState::Blank,{},false};
    }
};
} // namespace tb