#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace taskbar::history_scale {
enum class Mode { Linear, Logarithmic, Balanced };

// Fit once to the totals of the selected period, never just the visible rows.
class Scale {
    using Bytes = std::uint64_t;
    double peak_{}, logPeak_{}, exponent_{1.};
public:
    Scale() = default;
    explicit Scale(std::vector<Bytes> totals) {
        std::erase(totals, Bytes{0});
        if (totals.empty()) return;
        peak_ = double(*std::max_element(totals.begin(), totals.end()));
        logPeak_ = std::log1p(peak_);
        auto mid = totals.begin() + totals.size() / 2;
        std::nth_element(totals.begin(), mid, totals.end());
        double median = double(*mid);
        // The midpoint on a multiplicative scale is the geometric mean.
        if (totals.size() % 2 == 0)
            median = std::sqrt(median * double(*std::max_element(totals.begin(), mid)));
        const double stops = std::log2(peak_ / median);
        exponent_ = 0.20 + 0.60 / (1. + 0.50 * stops);
    }

    double fraction(Bytes value, Mode mode) const noexcept {
        if (!value || !peak_) return 0.;
        const double v = double(value);
        if (v >= peak_) return 1.;
        if (mode == Mode::Linear) return v / peak_;
        if (mode == Mode::Logarithmic) return std::log1p(v) / logPeak_;
        return std::pow(v / peak_, exponent_);
    }
};
}
