#pragma once
#include <cstdint>

namespace tb::update {
using Tick=std::uint64_t;
enum class Phase { Idle, Checking, Current, Downloading, Verifying, Installing, Failed };
// Only resolving the latest stable tag is timed from the button click.
inline constexpr Tick checkBudgetMs=5000;
constexpr Tick checkDeadlineFrom(Tick start) noexcept {
    return start>UINT64_MAX-checkBudgetMs?UINT64_MAX:start+checkBudgetMs;
}
// A download has no elapsed-time cap. Bound a stalled network operation.
inline constexpr int transferIoTimeoutMs=30000;
constexpr bool busy(Phase p)noexcept{
    return p==Phase::Checking||p==Phase::Downloading||p==Phase::Verifying||p==Phase::Installing;
}
}
