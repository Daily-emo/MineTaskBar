#pragma once
#include <cstdint>

namespace taskbar {
// The Win32 move/size modal loop owns an HWND while the pointer owns its frame.
// Release retains the user's rectangle; only a later content action can rearm
// a moved (not manually sized) window. All operations are on the UI thread.
class SettingsGeometryOwner {
    std::uint64_t epoch_{1};
    bool interactive_{},hold_{},sized_{},placed_{};
public:
    bool Enter() noexcept {
        if(interactive_)return false;
        interactive_=true;hold_=true;++epoch_;return true;
    }
    void Move() noexcept { Enter();placed_=true; }
    void Size() noexcept { Enter();placed_=sized_=true; }
    void Exit() noexcept { interactive_=false; }
    void ContentChanged() noexcept { if(!interactive_&&!sized_)hold_=false; }
    void Reset() noexcept { ++epoch_;interactive_=hold_=sized_=placed_=false; }
    bool Automatic() const noexcept {return !interactive_&&!hold_&&!sized_;}
    bool Placed() const noexcept {return placed_;}
    std::uint64_t Epoch() const noexcept {return epoch_;}
};
}
