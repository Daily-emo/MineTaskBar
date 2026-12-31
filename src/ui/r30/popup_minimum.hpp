#pragma once
#include <windows.h>
#include <commctrl.h>
#include <algorithm>
namespace taskbar::popup_minimum {
// Minimum client sizes in DIP. Windows adds the monitor-specific frame.
// History: 44 sides + calendar 364 + legend gap 14 + card sides 20 + legend 72.
// Its short viewport scrolls the calendar/list while keeping tabs and Done visible.
inline constexpr int SettingsWidth=550, SettingsHeight=352, HistoryWidth=516, HistoryHeight=286;
inline int SettingsFrameWidth(UINT dpi,int chrome,int workWidth) noexcept{
    return (std::min)(workWidth,MulDiv(SettingsWidth,dpi,96)+(std::max)(0,chrome));
}
inline POINT Bounds(POINT native,UINT dpi,POINT chrome,POINT work,bool history) noexcept{
    const auto one=[dpi](LONG os,int dip,LONG nc,LONG area){
        return (std::min)(area,(std::max)(os,LONG(MulDiv(dip,dpi,96))+(std::max)(0L,nc)));
    };
    return {one(native.x,history?HistoryWidth:SettingsWidth,chrome.x,work.x),
            one(native.y,history?HistoryHeight:SettingsHeight,chrome.y,work.y)};
}
inline LRESULT CALLBACK Proc(HWND hwnd,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR history) noexcept{
    if(m==WM_NCDESTROY)RemoveWindowSubclass(hwnd,Proc,id);
    const LRESULT result=DefSubclassProc(hwnd,m,w,l);  // honor WinUI and Windows constraints first
    if(m==WM_GETMINMAXINFO&&l){
        MONITORINFO mi{sizeof(mi)};const UINT dpi=GetDpiForWindow(hwnd);
        RECT nc{};const auto style=DWORD(GetWindowLongPtrW(hwnd,GWL_STYLE)),ex=DWORD(GetWindowLongPtrW(hwnd,GWL_EXSTYLE));
        if(dpi&&GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&mi)
           &&AdjustWindowRectExForDpi(&nc,style,FALSE,ex,dpi)){
            auto& size=*reinterpret_cast<MINMAXINFO*>(l);
            size.ptMinTrackSize=Bounds(size.ptMinTrackSize,dpi,{nc.right-nc.left,nc.bottom-nc.top},
                            {mi.rcWork.right-mi.rcWork.left,mi.rcWork.bottom-mi.rcWork.top},history!=0);
        }
    }
    return result;
}
}
