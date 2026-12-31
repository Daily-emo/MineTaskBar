#pragma once
#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>

namespace taskbar::runtime {
using Tick=std::uint64_t;

// Compute a relative wait for each independent clock domain. Windows uptime
// drives power/menu/update deadlines. Sensor ages use sampling::Clock.
class WaitPlan {
    static constexpr std::uint32_t infinite=(std::numeric_limits<std::uint32_t>::max)();
    std::uint32_t timeout_=infinite;
public:
    void within(Tick delay)noexcept{
        if(delay<timeout_)timeout_=static_cast<std::uint32_t>(delay);
        else if(timeout_==infinite)timeout_=infinite-1;
    }
    void until(Tick now,std::optional<Tick> due)noexcept{
        if(due)within(*due>now?*due-now:0);
    }
    std::uint32_t timeout()const noexcept{return timeout_;}
};

// Preserve FIFO order. Return control to frame publication and completed
// operations between message bursts even if the queue never becomes empty.
struct Batch {
    using Clock=std::chrono::steady_clock;
    static constexpr unsigned limit=32;
    static constexpr auto budget=std::chrono::milliseconds(4);
    Clock::time_point started;
    unsigned count{};
    bool yieldAfter(Clock::time_point now)noexcept{
        return ++count>=limit||now-started>=budget;
    }
};
}

