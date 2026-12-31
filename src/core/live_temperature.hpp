#pragma once
#include "thermal_frame.hpp"

namespace tb {
// Consumes raw snapshots on the producer thread. A held view is never input.
struct LiveTemperature {
    std::uint64_t seq{},at{};
    unsigned consecutive{};
    bool observe(const Temperature& raw,std::uint64_t n,std::uint64_t ms) noexcept {
        bool valid=n && raw.sequence==n && raw.status==TempStatus::Valid &&
            std::isfinite(raw.cpu) && raw.count>0 && raw.count<=raw.cores.size();
        double peak=-1000;
        if(valid)for(unsigned i=0;i<raw.count;++i){
            const auto c=raw.cores[i];
            if(!std::isfinite(c)||c < -20 || c > 125){valid=false;break;}
            peak=std::max(peak,c);
        }
        const bool next=thermal_frame::adjacent(seq,n,at,ms);
        consecutive=(!valid||peak!=raw.cpu||n<=seq||ms<at)?0:
                    next?std::min(consecutive+1,3u):1;
        if(n>seq){seq=n;at=ms;}
        return consecutive==3;
    }
    bool live(bool elevated,bool initialized,std::uint64_t now) const noexcept {
        return elevated && initialized && consecutive==3 && now>=at &&
               now-at<=thermal_frame::maxGapMs;
    }
};
}
