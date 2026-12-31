#pragma once
#include "thermal_frame.hpp"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

namespace tb {
enum class EpisodeKind { HighTemperature, CoreSpread };
struct Episode {
    std::uint64_t started{};
    double peak{};
    std::optional<double> spread;
    EpisodeKind kind{EpisodeKind::HighTemperature};
    bool operator==(const Episode&) const = default;
};

class ThermalEvents {
    using Tick=std::uint64_t;
    struct Candidate {Tick stamp; double peak,spread; unsigned count;};
    std::optional<Candidate> first_;
    Tick lastSeq_{},lastTick_{};
    bool seen_{};

    void push(Episode episode) {
        if(recent.size()==capacity) recent.pop_back();
        recent.insert(recent.begin(),episode);
    }
    void extend(EpisodeKind kind,double peak,std::optional<double> spread) {
        // Inserting the other kind can move the active row off the front or even
        // evict it. Eviction must never resurrect an old, still-running episode.
        auto it=std::find_if(recent.begin(),recent.end(),[kind](const Episode& e){return e.kind==kind;});
        if(it==recent.end()) return;
        it->peak=std::max(it->peak,peak);
        if(spread && (!it->spread || *it->spread<*spread)) it->spread=*spread;
    }

public:
    static constexpr std::size_t capacity=5;
    static constexpr double highLimit=80.0;
    std::vector<Episode> recent;
    bool high{},largeSpread{};

    void update(const Temperature& t,Tick tick,Tick stamp,bool breakStream=false) {
        if(breakStream) { first_.reset();seen_=false; }
        if(!t.sequence || (seen_ && t.sequence<=lastSeq_)) return; // duplicate/stale delivery
        if(seen_ && !thermal_frame::adjacent(lastSeq_,t.sequence,lastTick_,tick)) {
            first_.reset();
        }
        lastSeq_=t.sequence;lastTick_=tick;seen_=true;
        if(t.status!=TempStatus::Valid || !std::isfinite(t.cpu)) {
            first_.reset();return; // a missed observation is NOT a recovery
        }
        const auto c=thermal_frame::inspect(t);
        if(!c.complete) {
            first_.reset();
            if(largeSpread) extend(EpisodeKind::CoreSpread,c.peak,std::nullopt);
        } else if(*c.observed<=thermal_frame::spreadLimit) {
            first_.reset();largeSpread=false; // only a complete low sample rearms this episode
        } else if(largeSpread) {
            extend(EpisodeKind::CoreSpread,c.peak,c.observed);
        } else if(first_ && first_->count==t.count) {
            push({first_->stamp,std::max(first_->peak,c.peak),
                  std::max(first_->spread,*c.observed),EpisodeKind::CoreSpread});
            first_.reset();largeSpread=true;
        } else {
            first_=Candidate{stamp,c.peak,*c.observed,t.count};
        }

        // High-temperature history is independent: strict >80 on even one
        // valid sample. Preserve the old finite-core and observed-spread rules.
        if(c.peak<=highLimit) {high=false;return;}
        if(!high) {push({stamp,c.peak,c.observed,EpisodeKind::HighTemperature});high=true;}
        else extend(EpisodeKind::HighTemperature,c.peak,c.observed);
    }
};
} // namespace tb