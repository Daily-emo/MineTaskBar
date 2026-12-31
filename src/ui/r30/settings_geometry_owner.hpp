#pragma once
#include <cstdint>

namespace taskbar {
// The system owns the frame during a native sizing loop. A horizontal
// resize changes only wrapping. A vertical resize sets a session-only
// height preference, never an upper bound on a later expansion.
class SettingsGeometryOwner {
    std::uint64_t epoch_{1};
    bool interactive_{},vertical_{},hold_{};
    double floorDip_{};
public:
    bool Enter() noexcept {
        if(interactive_)return false;
        interactive_=true;vertical_=false;++epoch_;
        return true;
    }
    void Size(bool vertical) noexcept {Enter();vertical_|=vertical;}
    void Exit(double clientHeightDip) noexcept {
        if(!interactive_)return;
        interactive_=false;hold_=vertical_;
        if(vertical_)floorDip_=clientHeightDip;
    }
    void ContentChanged() noexcept {hold_=false;}
    void Reset() noexcept {++epoch_;interactive_=vertical_=hold_=false;floorDip_=0;}
    bool Automatic() const noexcept {return !interactive_&&!hold_;}
    double HeightFloor() const noexcept {return floorDip_;}
    std::uint64_t Epoch() const noexcept {return epoch_;}
};
}
