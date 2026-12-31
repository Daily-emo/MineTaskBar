#pragma once
#include "thermal_frame.hpp"
#include <cmath>
#include <cstdint>
#include <optional>

namespace tb {

enum class TempViewState { Blank, Fresh, Held, Unavailable, PermissionDenied, NotIntegrated };

struct TempFrameView {
    TempViewState state{TempViewState::Blank};
    std::optional<double> celsius;
};

// Presentation only: no reads, sleeps, files or history updates. Run this once
// on the producing thread per RAW snapshot. Copy its result into that same
// snapshot; the renderer must never re-feed a Held value as a real reading.
class TemperatureDisplayPolicy {
    using Tick = std::uint64_t;
    static constexpr Tick carryLimitMs = thermal_frame::maxGapMs; // 1 s cadence plus scheduler slack
    Tick lastSeq_{}, lastTick_{}, lastGoodAt_{};
    bool seen_{};
    unsigned misses_{};
    std::optional<double> lastGood_;
    std::optional<Tick> firstMissAt_;
    TempFrameView view_{};

    TempFrameView missing(Tick now) noexcept {
        if (!firstMissAt_) firstMissAt_ = now;
        if (misses_ < 2) ++misses_;
        if (misses_ >= 2 || (now >= *firstMissAt_ && now - *firstMissAt_ >= 1000)) return {TempViewState::Unavailable, {}};
        if (lastGood_ && now >= lastGoodAt_ && now - lastGoodAt_ <= carryLimitMs)
            return {TempViewState::Held, lastGood_};
        return {};
    }

public:
    void reset() noexcept { *this = TemperatureDisplayPolicy{}; }

    [[nodiscard]] TempFrameView update(const Temperature& raw, Tick sequence, Tick now) noexcept {
        // One decision per sequence. Repainting cannot count another miss.
        if (seen_ && sequence == lastSeq_) return view_;
        if (seen_ && sequence < lastSeq_) return view_; // stale delivery is not a new frame
        if (seen_ && !thermal_frame::adjacent(lastSeq_,sequence,lastTick_,now)) {
            lastGood_.reset();
            if (now < lastTick_) { misses_ = 0; firstMissAt_.reset(); }
            else if (sequence != lastSeq_+1) misses_ = 0;
        }
        seen_ = true; lastSeq_ = sequence; lastTick_ = now;
        if (!sequence || raw.sequence != sequence) return view_ = missing(now);

        if (raw.status == TempStatus::PermissionDenied || raw.status == TempStatus::NotIntegrated) {
            lastGood_.reset(); misses_ = 0; firstMissAt_.reset();
            return view_ = {raw.status == TempStatus::PermissionDenied ? TempViewState::PermissionDenied
                                                                       : TempViewState::NotIntegrated, {}};
        }
        if (raw.status != TempStatus::Valid || !std::isfinite(raw.cpu))
            return view_ = missing(now);
        misses_ = 0; firstMissAt_.reset(); lastGood_ = raw.cpu; lastGoodAt_ = now;
        return view_ = {TempViewState::Fresh, raw.cpu};
    }
};
} // namespace tb
