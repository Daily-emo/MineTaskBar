#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>

namespace taskbar::placement_policy {
using Tick=std::uint64_t;
enum class Inventory { Anchored, Legacy, Failed };
struct Probe { bool run{},force{}; };
constexpr bool shouldNotify(bool initial,bool changed,bool force,bool hasSlot) noexcept {
    return initial||changed||(force&&hasSlot);
}

// All deadlines use the host's monotonic clock, in milliseconds. Shell events
// request a native probe, while a peer move never requires a UIA inventory.
class Schedule {
    static constexpr Tick never=(std::numeric_limits<Tick>::max)();
    static constexpr Tick frame=16,quiet=1000,watch=250,burst=200;
    static constexpr Tick retry=250,inventoryGap=200,audit=2400,noAnchor=350;
    Tick nativeAt_{},inventoryAt_{never},eventAt_{},retryAt_{},scanAfter_{},burstUntil_{};
    Tick missingDelay_{250},failureDelay_{noAnchor};
    bool shell_{},event_{},force_{},backoff_{};
public:
    static constexpr Tick cacheLifetime=3000;
    void event(bool tree,bool peer) noexcept {
        if(!shell_||(!tree&&!peer))return;
        event_=true;
        if(tree&&shell_&&!backoff_)
            inventoryAt_=(std::min)(inventoryAt_,(std::max)(eventAt_,scanAfter_));
    }
    void request() noexcept {if(shell_)force_=true;}
    Tick deadline() const noexcept {
        Tick due=(std::min)(nativeAt_,inventoryAt_);
        if(event_)due=(std::min)(due,eventAt_);
        if(force_)due=(std::min)(due,(std::max)(eventAt_,retryAt_));
        return due;
    }
    Tick wait(Tick now) const noexcept {
        const auto due=deadline();
        return due>now?due-now:0;
    }
    Probe begin(Tick now) noexcept {
        if(now<deadline())return {};
        event_=false;
        const bool forced=force_&&now>=retryAt_;
        if(forced){force_=false;retryAt_=now+retry;}
        return {true,forced};
    }
    void native(Tick now,bool valid,bool anchorChanged,bool trayMoved,bool watchClosely,
                Tick guardUntil=0) noexcept {
        eventAt_=now+frame;
        if(!valid){
            shell_=false;force_=false;burstUntil_=0;inventoryAt_=never;
            nativeAt_=now+missingDelay_;
            missingDelay_=(std::min)(missingDelay_*2,quiet);
            return;
        }
        if(!shell_||anchorChanged){
            inventoryAt_=(std::max)(now,scanAfter_);
            failureDelay_=noAnchor;backoff_=false;burstUntil_=0;
        }
        shell_=true;missingDelay_=250;
        if(trayMoved)burstUntil_=now+burst;
        nativeAt_=now+(now<burstUntil_?frame:watchClosely?watch:quiet);
        if(guardUntil>now)nativeAt_=(std::min)(nativeAt_,guardUntil);
    }
    // An absent/invalid repeater is not permission to bypass a failed scan's
    // backoff. A fresh anchor is the only reason to reset those failures.
    bool scan(Tick now,bool envelopeChanged) noexcept {
        if(!shell_)return false;
        if(envelopeChanged&&!backoff_)inventoryAt_=(std::min)(inventoryAt_,scanAfter_);
        if(now<inventoryAt_)return false;
        scanAfter_=now+inventoryGap;
        return true;
    }
    void scanned(Tick now,Inventory result) noexcept {
        scanAfter_=now+inventoryGap;
        backoff_=result!=Inventory::Anchored;
        if(result==Inventory::Failed){
            inventoryAt_=now+failureDelay_;
            failureDelay_=(std::min)(failureDelay_*2,audit);
        }else{
            failureDelay_=noAnchor;
            inventoryAt_=now+(result==Inventory::Anchored?audit:noAnchor);
        }
    }
    void expireAt(Tick expires) noexcept {nativeAt_=(std::min)(nativeAt_,expires);}
};
}
