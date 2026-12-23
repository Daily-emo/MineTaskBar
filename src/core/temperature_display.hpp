#pragma once
#include "thermal_frame.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace tb {

enum class TempViewState { Blank, Fresh, Held, Unavailable, PermissionDenied, NotIntegrated };

struct TempFrameView {
    TempViewState state{TempViewState::Blank};
    std::optional<double> celsius;
    bool spreadWarning{};
};

// Presentation only: no reads, sleeps, files or history updates. Run this once
// on the producing thread per RAW snapshot. Copy its result into that same
// snapshot; the renderer must never re-feed a Held value as a real reading.
class TemperatureDisplayPolicy {
    using Tick = std::uint64_t;
    static constexpr Tick carryLimitMs = thermal_frame::maxGapMs; // 1 s cadence plus scheduler slack
    static constexpr Tick warningMs = 2000;
    Tick lastSeq_{}, lastTick_{}, lastGoodAt_{}, warningUntil_{};
    bool seen_{}, firedForThisHighRun_{};
    unsigned misses_{}, consecutiveHigh_{}, lastCoreCount_{};
    std::optional<double> lastGood_;
    std::optional<Tick> firstMissAt_;
    TempFrameView view_{};

    void breakSpread() noexcept {
        consecutiveHigh_ = lastCoreCount_ = 0;
        firedForThisHighRun_ = false;
        warningUntil_ = 0;
    }

    TempFrameView missing(Tick now) noexcept {
        breakSpread();
        if (!firstMissAt_) firstMissAt_ = now;
        if (misses_ < 2) ++misses_;
        if (misses_ >= 2 || (now >= *firstMissAt_ && now - *firstMissAt_ >= 1000)) return {TempViewState::Unavailable, {}, false};
        if (lastGood_ && now >= lastGoodAt_ && now - lastGoodAt_ <= carryLimitMs)
            return {TempViewState::Held, lastGood_, false};
        return {TempViewState::Blank, {}, false};
    }

    bool spread(const Temperature& t, Tick now) noexcept {
        // count is the expected roster; a missing core is NaN. Mutating count
        // or skipping any non-finite core would compare different sets.
        const auto frame=thermal_frame::inspect(t);
        if (!frame.complete) {breakSpread();return false;}
        if (lastCoreCount_ != t.count) { breakSpread(); lastCoreCount_ = t.count; }
        if (*frame.observed > thermal_frame::spreadLimit) {
            if (consecutiveHigh_ < 2) ++consecutiveHigh_;
            if (consecutiveHigh_ == 2 && !firedForThisHighRun_) {
                firedForThisHighRun_ = true;
                if (now >= warningUntil_) {
                    const Tick cap = std::numeric_limits<Tick>::max();
                    warningUntil_ = now > cap - warningMs ? cap : now + warningMs;
                }
            }
        } else {
            consecutiveHigh_ = 0;
            firedForThisHighRun_ = false;
        }
        return now < warningUntil_;
    }

public:
    void reset() noexcept { *this = TemperatureDisplayPolicy{}; }

    [[nodiscard]] TempFrameView update(const Temperature& raw, Tick sequence, Tick now) noexcept {
        // One decision per sequence; repainting cannot advance either streak.
        if (seen_ && sequence == lastSeq_) return view_;
        if (seen_ && sequence < lastSeq_) return view_; // stale delivery is not a new frame
        if (seen_ && !thermal_frame::adjacent(lastSeq_,sequence,lastTick_,now)) {
            breakSpread(); lastGood_.reset();
            if (now < lastTick_) { misses_ = 0; firstMissAt_.reset(); }
            else if (sequence != lastSeq_+1) misses_ = 0;
        }
        seen_ = true; lastSeq_ = sequence; lastTick_ = now;
        if (!sequence || raw.sequence != sequence) return view_ = missing(now);

        if (raw.status == TempStatus::PermissionDenied || raw.status == TempStatus::NotIntegrated) {
            breakSpread(); lastGood_.reset(); misses_ = 0; firstMissAt_.reset();
            return view_ = {raw.status == TempStatus::PermissionDenied ? TempViewState::PermissionDenied
                                                                       : TempViewState::NotIntegrated, {}, false};
        }
        if (raw.status != TempStatus::Valid || !std::isfinite(raw.cpu))
            return view_ = missing(now);
        misses_ = 0; firstMissAt_.reset(); lastGood_ = raw.cpu; lastGoodAt_ = now;
        return view_ = {TempViewState::Fresh, raw.cpu, spread(raw, now)};
    }
};
} // namespace tb
