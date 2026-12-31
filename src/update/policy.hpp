#pragma once
#include <cstdint>

namespace tb::update {
using Tick=std::uint64_t;
enum class Phase { Idle, Checking, Current, Downloading, Verifying, Installing, Failed };
inline constexpr Tick networkBudgetMs=5000;
constexpr Tick networkDeadline(Tick start) noexcept {
    return start>UINT64_MAX-networkBudgetMs?UINT64_MAX:start+networkBudgetMs;
}
constexpr bool networking(Phase p)noexcept{
    return p==Phase::Checking||p==Phase::Downloading;
}
constexpr bool busy(Phase p)noexcept{
    return networking(p)||p==Phase::Verifying||p==Phase::Installing;
}
}
