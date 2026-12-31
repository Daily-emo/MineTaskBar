#pragma once
#include "../temperature/source.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace tb::thermal_frame {
// Exactly the same time and sample continuity rules are used by the transient
// taskbar advice and by the durable-for-this-run spread episode detector.
inline constexpr std::uint64_t maxGapMs=1200;
inline constexpr double spreadLimit=20.0;
inline bool adjacent(std::uint64_t lastSeq,std::uint64_t seq,
                     std::uint64_t lastMs,std::uint64_t now) noexcept {
    return seq>lastSeq && seq-lastSeq==1 && now>=lastMs && now-lastMs<=maxGapMs;
}
struct Cores {
    double peak;                       // valid package/core observations only
    std::optional<double> observed;    // spread over observed cores if at least two
    bool complete;                     // entire declared roster was usable
};
inline Cores inspect(const Temperature& t) noexcept {
    double peak=t.cpu,lo=0,hi=0;
    unsigned good=0;
    for(unsigned i=0;i<std::min<unsigned>(t.count,t.cores.size());++i) {
        const double c=t.cores[i];
        if(!std::isfinite(c)) continue;
        if(good==0) lo=hi=c;
        else {lo=std::min(lo,c);hi=std::max(hi,c);}
        peak=std::max(peak,c);++good;
    }
    return {peak,good>=2?std::optional<double>(hi-lo):std::nullopt,
            good>=2 && good==t.count && t.count<=t.cores.size()};
}
} // namespace tb::thermal_frame