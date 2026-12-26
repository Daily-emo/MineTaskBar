#pragma once
#include "history_calendar.hpp"
#include "popup_minimum.hpp"
#include "../login_entry.hpp"
#include "../startup_cleanup.hpp"
#include "../launch_mode.hpp"
#include <shobjidl.h>
#include <commctrl.h>
#include <future>
#include <memory>
#include <shellapi.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include "../../sampling/sampler.hpp"
#include "../../storage/settings.hpp"
#include "../../temperature/hawk.hpp"
#include "adapter.hpp"
#include "../explorer_launch.hpp"
#include "module.hpp"
#include "settings_geometry_owner.hpp"
#include "placement.hpp"
#include "style.hpp"
#include "ui_wake.hpp"
#include "refresh_rates.hpp"
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <limits>
namespace taskbar {
namespace UI=winrt::Microsoft::UI;
namespace X=UI::Xaml;
namespace H=X::Hosting;
namespace C=X::Controls;
using winrt::box_value;
using winrt::hstring;

inline C::TextBlock Text(std::wstring_view t,double size=14) {
    C::TextBlock b;b.Text(hstring{t});b.FontSize(size);return b;
}
inline C::Button Action(std::wstring_view label){
    C::Button b;b.Content(box_value(hstring{label}));return b;
}
inline void SetName(X::DependencyObject const& object,std::wstring_view name){
    X::Automation::AutomationProperties::SetName(object,hstring{name});
}
struct Surface {
    HWND hwnd{}, core{};
    H::DesktopWindowXamlSource source{nullptr};
    void Init(HWND handle) {
        hwnd=handle;
        source=H::DesktopWindowXamlSource{};
        source.Initialize(UI::GetWindowIdFromWindow(handle));
        core=UI::GetWindowFromWindowId(source.SiteBridge().WindowId());
        if(!core||GetAncestor(core,GA_PARENT)!=handle)winrt::throw_hresult(E_FAIL);
        Layout();
    }
    void Layout() const{
        RECT bounds{},previous{};POINT topLeft{};
        if(IsWindow(core)&&GetClientRect(hwnd,&bounds)){
            if(IsWindowVisible(core)&&GetWindowRect(core,&previous)&&ClientToScreen(hwnd,&topLeft)&&
               previous.left==topLeft.x&&previous.top==topLeft.y&&previous.right-previous.left==bounds.right&&previous.bottom-previous.top==bounds.bottom)return;
            SetWindowPos(core,nullptr,0,0,bounds.right,bounds.bottom,SWP_NOACTIVATE|SWP_NOZORDER|SWP_SHOWWINDOW);
        }
    }
    void Close(){
        if(source){try{source.Content(nullptr);source.Close();}catch(...){}source=nullptr;}
        if(IsWindow(hwnd))DestroyWindow(hwnd);
        hwnd=nullptr;core=nullptr;
    }
};
class Desktop {
    HINSTANCE exe_;
    bool testRequested_{};
    tb::Snapshot shown_{};
    static constexpr bool qa_=false; // This shipped entry point has never enabled the old R30 diagnostics.
    logon::TestRegistry logonTest_{qa_};
    Module panel_;
    tb::Settings settingsData_{tb::exeDir()};
    tb::HawkTemperature temperature_{tb::exeDir()};
    std::unique_ptr<tb::Sampler> sampler_;
    ViewState state_;
    ViewJournal thermalJournal_;
    std::future<bool> preferencesWorker_;uint64_t prefsWanted_{},prefsStarted_{},prefsSaved_{},prefsFailed_{};
    C::StackPanel settingsPage_{nullptr};
    C::Expander settingsAbout_{nullptr};
    C::ScrollViewer settingsScroll_{nullptr};
    double settingsHeaderHeight_{48};
    C::TextBlock settingsAboutLabel_{nullptr};
    std::vector<X::FrameworkElement> settingsInputs_;
    UI::Dispatching::DispatcherQueueTimer settingsResizeTimer_{nullptr};
    Clock::time_point settingsResizeStart_{};
    int settingsStartHeight_{},settingsGoalHeight_{},settingsStartY_{},settingsGoalY_{};
    bool settingsPreparing_{},settingsAwaitingLog_{},settingsAboutClosing_{};
    SettingsGeometryOwner settingsGeometry_;
    bool settingsNativeTracking_{};
    struct WarmGeometry { HMONITOR monitor{}; RECT work{},bounds{}; UINT dpi{}; int count{},wChrome{},hChrome{}; bool commonScale{}; } warmGeometry_;
    struct PreparedEvent {thermal_events::Event input{};std::array<std::wstring,4> text;};
    std::array<PreparedEvent,thermal_events::Capacity> preparedEvents_{};
    size_t preparedCount_=0;
    bool warmQueued_{};
    uint64_t settingsLogDeadline_{};
    static constexpr X::CornerRadius SettingsCorners{10,10,10,10};
    C::Grid thermalTable_{nullptr};
    C::TextBlock thermalStatus_{nullptr};
    std::vector<std::array<C::TextBlock,4>> thermalCells_;
    bool settingsFitQueued_{};
    Surface tray_;
    HWND sessionWindow_{};
    X::Window settings_{nullptr},history_{nullptr};
    struct PopupLife {
        HWND hwnd{};
        bool closed{},reopenRequested{};
        std::shared_ptr<int> events;
    };
    std::array<PopupLife,2> popupLife_;
    C::MenuFlyout menu_{nullptr};
    HWND menuPopup_{},menuForeground_{},menuWatchHost_{};
    bool menuMouseSink_{};
    static constexpr UINT_PTR MenuFocusTimer=0xD119;
    X::UIElement menuVisual_{nullptr};
    UI::Composition::Compositor motionCompositor_{nullptr};
    UI::Composition::ScalarKeyFrameAnimation menuFade_{nullptr};
    UI::Composition::Vector3KeyFrameAnimation menuSlide_{nullptr};
    bool menuMotionAvailable_=true;
    X::UIElement historyTransition_{nullptr};
    UI::Composition::Compositor historyCompositor_{nullptr};
    UI::Composition::ScalarKeyFrameAnimation historyFade_{nullptr};
    UI::Composition::Vector3KeyFrameAnimation historySlide_{nullptr};
    static constexpr double SettingsChoiceWidth=144;
    C::Grid chooseAppRow_{nullptr};
    C::Button chooseApp_{nullptr};
    C::TextBlock settingNote_{nullptr};
    C::ListView historyList_{nullptr};
    struct HistoryRow { std::array<std::wstring,4> text; double chart{}; bool empty{}; unsigned band{}; };
    std::vector<HistoryRow> historyRows_;
    int displayedHistoryPeriod_=-1,displayedHistoryScale_=-1;
    unsigned historyContainers_{};
    int period_=2,sizeMode_=0,frame_=0,errors_=0;
    bool verifiedSettingsMaterial_{},verifiedHistoryMaterial_{},historyCalendar_{};
    bool attached_=false,menuOpen_=false;ULONGLONG menuRequest_=0;
    std::shared_ptr<UiWake> wake_=std::make_shared<UiWake>();
    PositionTracker geometry_; std::optional<LayoutSample> deferredPlacement_;
    std::shared_ptr<int> alive_=std::make_shared<int>(0);
    UINT_PTR ticker_{},reflow_{},persist_{};
    static inline constexpr wchar_t Name[]=L"DailyEmo.TaskBar.Native.Host.010";
    static inline constexpr UINT ContextTest=WM_APP+111,CloseContextTest=WM_APP+112;
    static constexpr int InitialWidth=568,InitialHeight=400; // bootstrap only; measured before activation
    static std::wstring SysTaskManager(){
        wchar_t root[MAX_PATH]{};
        if(UINT n=GetSystemDirectoryW(root,_countof(root));n>0&&n<_countof(root))return std::wstring{root}+L"\\Taskmgr.exe";
        return {};
    }
    void TaskManager(){
        if(qa_)return;
        const auto full=SysTaskManager();
        if(!IsPermittedApp(full))return;
        STARTUPINFOW si{};si.cb=sizeof(si);
        PROCESS_INFORMATION process{};
        if(CreateProcessW(full.c_str(),nullptr,nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&process)){
            CloseHandle(process.hThread);CloseHandle(process.hProcess);
        }
    }
    tb::memory_action::Job memoryAction_;
    void AssignedApplication(){
        if(qa_)return;
        if(tb::memory_action::builtin(state_.app)){memoryAction_.start();return;}
        const auto& target=state_.app;
        if(!IsPermittedApp(target)){Settings();return;}
        if(!tb::user_shell::open(target))Settings();
    }
    static LRESULT CALLBACK Callback(HWND hwnd,UINT msg,WPARAM first,LPARAM second) noexcept {
        if(msg==WM_NCCREATE){
            auto cs=reinterpret_cast<CREATESTRUCTW*>(second);SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        }
        auto self=reinterpret_cast<Desktop*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
        if(self){try{return self->Dispatch(hwnd,msg,first,second);}
          catch(winrt::hresult_error const& e){self->errors_++;if(self->qa_)self->Trace(winrt::to_string(e.message()).c_str());}
          catch(...){self->errors_++;}}
        return DefWindowProcW(hwnd,msg,first,second);
    }
    ULONGLONG takeoverDeadline_{};
    LRESULT Dispatch(HWND hwnd,UINT msg,WPARAM a,LPARAM b){
        if(hwnd==sessionWindow_&&msg==WM_CLOSE){PostQuitMessage(0);return 0;}
        if(hwnd==sessionWindow_&&msg==WM_APP+1){RenderFrame();return 0;}
        if(hwnd==sessionWindow_&&msg==WM_POWERBROADCAST&&a==PBT_APMRESUMEAUTOMATIC&&sampler_){sampler_->resume();return TRUE;}
        if(hwnd==sessionWindow_&&(msg==WM_DISPLAYCHANGE||msg==WM_SETTINGCHANGE||msg==WM_TIMECHANGE)){
            warmGeometry_={};PrepareEventText(true);QueueWarmSettings();QueueSettingsFit();
        }
        if(hwnd==sessionWindow_&&msg==WM_QUERYENDSESSION)return TRUE;
        if(hwnd==sessionWindow_&&msg==WM_ENDSESSION){
            if(a){if(sampler_)sampler_->stop();temperature_.close();PostQuitMessage(0);}
            return 0;
        }
        if(menuOpen_&&hwnd==menuWatchHost_){
            if(msg==WM_INPUT&&menuMouseSink_)ReadMenuMouse(reinterpret_cast<HRAWINPUT>(b));
            else if(msg==WM_TIMER&&a==MenuFocusTimer){CheckMenuFocus();return 0;}
        }
        if(msg==WM_SIZE&&hwnd==tray_.hwnd)tray_.Layout();
        else if(msg==WM_CLOSE&&hwnd==tray_.hwnd){PostQuitMessage(0);return 0;}
        else if(msg==CloseContextTest&&hwnd==tray_.hwnd&&qa_){menu_.Hide();return 0;}
        else if((msg==WM_CONTEXTMENU||msg==ContextTest)&&hwnd==tray_.hwnd){
            if(msg!=ContextTest||qa_)OpenContext(b==LPARAM(-1),b==LPARAM(-1)?"Win32 keyboard":"Win32 context");
            return 0;
        }
        return DefWindowProcW(hwnd,msg,a,b);
    }
    void Trace(const char* text) const {
        if(!qa_)return;
        auto fd=GetStdHandle(STD_ERROR_HANDLE);
        if(fd&&fd!=INVALID_HANDLE_VALUE){DWORD count{};WriteFile(fd,text,(DWORD)strlen(text),&count,nullptr);}
    }

    void TraceTime(const char* event) const {
        if(!qa_)return;
        LARGE_INTEGER time{};QueryPerformanceCounter(&time);
        char msg[160]{};
        snprintf(msg,sizeof msg,"%s [qpc=%lld]\n",event,time.QuadPart);
        Trace(msg);
    }

    static bool SystemAnimations() noexcept {
        try { return winrt::Windows::UI::ViewManagement::UISettings().AnimationsEnabled(); }
        catch(...){ BOOL on=FALSE;return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&on,0)&&on; }
    }
    void PrepareMenuMotion(UI::Composition::Compositor const& compositor){
        if(menuSlide_&&compositor==motionCompositor_)return;
        using namespace std::chrono_literals;
        auto ease=compositor.CreateCubicBezierEasingFunction({0.18f,0.63f},{0.28f,1.f});
        auto fade=compositor.CreateScalarKeyFrameAnimation();
        fade.Target(L"Opacity");fade.Duration(118ms);fade.InsertKeyFrame(0.f,0.35f);fade.InsertKeyFrame(1.f,1.f,ease);
        auto slide=compositor.CreateVector3KeyFrameAnimation();
        slide.Target(L"Translation");slide.Duration(126ms);slide.InsertKeyFrame(0.f,{0.f,7.f,0.f});slide.InsertKeyFrame(1.f,{0.f,0.f,0.f},ease);
        motionCompositor_=compositor;menuFade_=fade;menuSlide_=slide;
    }
    void ResetMenuMotion() noexcept {
        if(!menuVisual_)return;
        try {
            menuVisual_.StopAnimation(menuFade_);menuVisual_.StopAnimation(menuSlide_);
            menuVisual_.Opacity(1.f);menuVisual_.Translation({0.f,0.f,0.f});
        }catch(...){}
        menuVisual_=nullptr;
    }
    void AnimateMenu() noexcept {
        if(!menuMotionAvailable_||!SystemAnimations()){
            TraceTime("menu motion skipped (system preference or native fallback)");return;
        }
        try {
            if(!menu_.Items().Size())return;
            X::DependencyObject ancestor=menu_.Items().GetAt(0);
            C::MenuFlyoutPresenter presenter{nullptr};
            for(unsigned i=0;ancestor&&i<14;i++){
                if((presenter=ancestor.try_as<C::MenuFlyoutPresenter>()))break;
                ancestor=X::Media::VisualTreeHelper::GetParent(ancestor);
            }
            if(!presenter){
                auto tag=panel_.Surface().XamlRoot();
                for(auto const& popup:X::Media::VisualTreeHelper::GetOpenPopupsForXamlRoot(tag)){
                    if((presenter=popup.Child().try_as<C::MenuFlyoutPresenter>()))break;
                    auto content=popup.Child();
                    if(content&&X::Media::VisualTreeHelper::GetChildrenCount(content)==1)
                        if((presenter=X::Media::VisualTreeHelper::GetChild(content,0).try_as<C::MenuFlyoutPresenter>()))break;
                }
            }
            if(!presenter)winrt::throw_hresult(E_FAIL);
            X::UIElement content=presenter;
            if(X::Media::VisualTreeHelper::GetChildrenCount(presenter)==1){
                if(auto child=X::Media::VisualTreeHelper::GetChild(presenter,0).try_as<X::UIElement>())content=child;
            }
            auto visual=H::ElementCompositionPreview::GetElementVisual(content);
            PrepareMenuMotion(visual.Compositor());
            menuVisual_=content;
            content.StartAnimation(menuFade_);
            content.StartAnimation(menuSlide_);
            TraceTime("menu compositor started");
        }catch(...){
            ResetMenuMotion();menuMotionAvailable_=false;
            TraceTime("menu compositor unavailable; use native default on next open");
        }
    }

    // Explorer owns the taskbar. A click back into an already-active window
    // need not activate anything, so deactivation alone is not light dismiss.
    // Observe mouse button-downs ONLY for the lifetime of this popup. No
    // keyboard registration, capture, injected hooks, suppression or replay.
    HWND PopupSite() const noexcept {
        // A Settings ComboBox can also have a popup on this thread: select
        // the visible popup nearest the taskbar button, not an unrelated flyout.
        struct Match {RECT tile{};HWND hwnd{};long long score=LLONG_MAX;} pick;
        if(!GetWindowRect(tray_.hwnd,&pick.tile))return nullptr;
        EnumThreadWindows(GetCurrentThreadId(),[](HWND h,LPARAM data)->BOOL{
            auto& m=*reinterpret_cast<Match*>(data);RECT r{};wchar_t klass[96]{};
            if(!IsWindowVisible(h)||!GetWindowRect(h,&r)||!GetClassNameW(h,klass,_countof(klass))||
               wcscmp(klass,L"Microsoft.UI.Content.PopupWindowSiteBridge"))return TRUE;
            const long long dx=(std::max)({0L,r.left-m.tile.right,m.tile.left-r.right});
            const long long dy=(std::max)({0L,r.top-m.tile.bottom,m.tile.top-r.bottom});
            const auto score=dx*dx+dy*dy;
            if(score<m.score){m.score=score;m.hwnd=h;}return TRUE;
        },reinterpret_cast<LPARAM>(&pick));
        return pick.hwnd;
    }
    static bool MouseSlot(HWND& target) noexcept {
        // Raw-device registration is per process, not per library. Never steal
        // or remove a slot that WinUI or another component already owns.
        UINT n=0;
        if(GetRegisteredRawInputDevices(nullptr,&n,sizeof(RAWINPUTDEVICE))==UINT(-1))return false;
        RAWINPUTDEVICE list[16]{};
        if(n>_countof(list)||(n&&GetRegisteredRawInputDevices(list,&n,sizeof list[0])==UINT(-1)))return false;
        for(UINT i=0;i<n;++i)if(list[i].usUsagePage==1&&list[i].usUsage==2){
            target=list[i].hwndTarget;return true;
        }
        target=reinterpret_cast<HWND>(INVALID_HANDLE_VALUE);return true;
    }
    void StopMenuDismiss() noexcept {
        if(menuWatchHost_)KillTimer(menuWatchHost_,MenuFocusTimer);
        HWND current{};
        if(menuMouseSink_&&MouseSlot(current)&&current==menuWatchHost_){
            RAWINPUTDEVICE remove{1,2,RIDEV_REMOVE,nullptr};
            RegisterRawInputDevices(&remove,1,sizeof remove);
        }
        menuMouseSink_=false;menuPopup_=menuForeground_=menuWatchHost_=nullptr;
    }
    void StartMenuDismiss() noexcept {
        StopMenuDismiss();
        menuWatchHost_=tray_.hwnd;
        if(!menuWatchHost_)return;
        menuPopup_=PopupSite();menuForeground_=GetForegroundWindow();
        HWND current{};
        if(MouseSlot(current)&&current==INVALID_HANDLE_VALUE){
            RAWINPUTDEVICE mouse{1,2,RIDEV_INPUTSINK,menuWatchHost_};
            menuMouseSink_=RegisterRawInputDevices(&mouse,1,sizeof mouse)!=FALSE;
        }
        SetTimer(menuWatchHost_,MenuFocusTimer,32,nullptr);
        Trace(menuMouseSink_?"popup pointer observer active\n":"popup pointer fallback active\n");
    }
    bool InsideMenu(POINT p) noexcept {
        if(!menuPopup_||!IsWindowVisible(menuPopup_))menuPopup_=PopupSite();
        const auto hit=WindowFromPoint(p);
        return menuPopup_&&hit&&(hit==menuPopup_||IsChild(menuPopup_,hit));
    }
    void OutsideButton(POINT p) {
        if(!InsideMenu(p)){Trace("outside pointer dismiss\n");menu_.Hide();}
    }
    void ReadMenuMouse(HRAWINPUT input) {
        RAWINPUT packet{};UINT n=sizeof packet;
        if(GetRawInputData(input,RID_INPUT,&packet,&n,sizeof(RAWINPUTHEADER))==UINT(-1)||
           packet.header.dwType!=RIM_TYPEMOUSE)return;
        constexpr USHORT downs=RI_MOUSE_LEFT_BUTTON_DOWN|RI_MOUSE_RIGHT_BUTTON_DOWN|
            RI_MOUSE_MIDDLE_BUTTON_DOWN|RI_MOUSE_BUTTON_4_DOWN|RI_MOUSE_BUTTON_5_DOWN;
        if(packet.data.mouse.usButtonFlags&downs){
            const DWORD pos=GetMessagePos();
            OutsideButton({static_cast<short>(LOWORD(pos)),static_cast<short>(HIWORD(pos))});
        }
    }
    void CheckMenuFocus(){
        const HWND current=GetForegroundWindow();
        if(current&&current!=menuForeground_&&current!=menuPopup_){
            Trace("foreground changed dismiss\n");menu_.Hide();return;
        }
        if(current)menuForeground_=current;
        if(!menuMouseSink_){
            POINT p{};
            if((GetAsyncKeyState(VK_LBUTTON)<0||GetAsyncKeyState(VK_RBUTTON)<0||GetAsyncKeyState(VK_MBUTTON)<0)
               &&GetCursorPos(&p))OutsideButton(p);
        }
    }
    void OpenContext(bool keyboard,const char* reason){
        if(!attached_||menuOpen_||menuRequest_||menu_.IsOpen())return;
        menuRequest_=GetTickCount64();
        TraceTime(reason);
        try {
            menu_.AreOpenCloseAnimationsEnabled(!menuMotionAvailable_);
            C::Primitives::FlyoutShowOptions options;
            options.Placement(C::Primitives::FlyoutPlacementMode::Top);
            options.ShowMode(keyboard?C::Primitives::FlyoutShowMode::Standard:C::Primitives::FlyoutShowMode::Transient);
            menu_.as<C::Primitives::FlyoutBase>().ShowAt(panel_.Surface(),options);
            if(!menu_.IsOpen()&&!menuOpen_)menuRequest_=0;
        }
        catch(winrt::hresult_error const& error){menuRequest_=0;++errors_;Trace(winrt::to_string(error.message()).c_str());}
    }

    void SetupMenu(){
        menu_=C::MenuFlyout{};
        menu_.AreOpenCloseAnimationsEnabled(false);
        menu_.Placement(C::Primitives::FlyoutPlacementMode::Top);
        auto theme=X::Application::Current().Resources();
        auto key=box_value(L"DefaultMenuFlyoutPresenterStyle");
        if(theme.HasKey(key)){
            auto native=theme.Lookup(key).try_as<X::Style>();
            if(native){menu_.MenuFlyoutPresenterStyle(native);Trace("Microsoft default menu style attached\n");}
        }
        menu_.Opening([this](auto&&,auto&&){if(!menuRequest_)menuRequest_=GetTickCount64();TraceTime("WinUI MenuFlyout.Opening");});
        menu_.Opened([this](auto&&,auto&&){
            // Never put geometry or string preparation ahead of the menu's own first frame.
            QueueWarmSettings();
            char msg[120]{};
            const auto time=GetTickCount64(),delay=menuRequest_?time-menuRequest_:0;
            snprintf(msg,sizeof msg,"WinUI MenuFlyout.Opened after %llu ms (uptime %llu)\n",time?delay:0,time);
            menuOpen_=true;menuRequest_=0;Trace(msg);TraceTime("WinUI MenuFlyout.Opened QPC");StartMenuDismiss();AnimateMenu();
        });
        menu_.Closed([this](auto&&,auto&&){
            StopMenuDismiss();ResetMenuMotion();menuOpen_=false;menuRequest_=0;Trace("native menu closed\n");
        });
        auto item=[&](std::wstring_view name,const C::IconElement& icon,auto callback){
            C::MenuFlyoutItem row;row.Text(hstring{name});row.Icon(icon);
            row.Click(callback);menu_.Items().Append(row);
        };
        item(L"历史流量统计",C::SymbolIcon(C::Symbol::Clock),[this](auto&&,auto&&){History();});
        C::FontIcon performance;performance.FontFamily(X::Media::FontFamily(L"Segoe Fluent Icons"));performance.Glyph(L"\uE9D2"); // Native performance chart.
        item(L"任务管理器",performance,[this](auto&&,auto&&){TaskManager();});
        item(L"设置",C::SymbolIcon(C::Symbol::Setting),[this](auto&&,auto&&){Settings();});
        item(L"退出",C::SymbolIcon(C::Symbol::Cancel),[](auto&&,auto&&){PostQuitMessage(0);});
        auto content=panel_.Surface();
        // One opening owner: no ContextFlyout auto-opening alongside the
        // XAML pointer/keyboard routing and a Win32 host fallback.
        content.PointerReleased([this](auto&&,X::Input::PointerRoutedEventArgs const& e){
            auto point=e.GetCurrentPoint(panel_.Surface());
            if(point.Properties().PointerUpdateKind()!=UI::Input::PointerUpdateKind::RightButtonReleased)return;
            const auto where=point.Position();
            if(where.X<0||where.Y<0||where.X>=212||where.Y>=32)return;
            e.Handled(true);
            OpenContext(false,"XAML right release");
        });
        content.ContextRequested([this](X::UIElement const& sender,X::Input::ContextRequestedEventArgs const& e){
            winrt::Windows::Foundation::Point where{};
            const bool keyboard=!e.TryGetPosition(sender,where);
            e.Handled(true);
            OpenContext(keyboard,keyboard?"XAML keyboard":"XAML context gesture");
        });
        content.IsDoubleTapEnabled(true);
        content.DoubleTapped([this](auto&&,auto&& e){e.Handled(true);AssignedApplication();});
    }

    static void PositionPopup(HWND hwnd,int widthDip,int heightDip){
        MONITORINFO m{};m.cbSize=sizeof(m);
        HMONITOR mon=MonitorFromWindow(GetForegroundWindow(),MONITOR_DEFAULTTOPRIMARY);
        if(!GetMonitorInfoW(mon,&m))return;
        if(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST)!=mon)
            SetWindowPos(hwnd,nullptr,m.rcWork.left,m.rcWork.top,0,0,SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOSIZE);
        int dpi=GetDpiForWindow(hwnd);if(dpi<=0)dpi=96;
        auto r=m.rcWork;const LONG w=(std::min)(LONG(MulDiv(widthDip,dpi,96)),r.right-r.left);
        const LONG h=(std::min)(LONG(MulDiv(heightDip,dpi,96)),r.bottom-r.top);
        SetWindowPos(hwnd,nullptr,r.left+(r.right-r.left-w)/2,r.top+(r.bottom-r.top-h)/2,w,h,SWP_NOACTIVATE|SWP_NOZORDER);
    }

    HWND HostWindow(X::Window const& window) const {
        return window?UI::GetWindowFromWindowId(window.AppWindow().Id()):nullptr;
    }
    void ReleaseClosedDesktopWindows(){
        for(unsigned i=0;i<popupLife_.size();++i){
            auto& life=popupLife_[i];
            if(!life.closed||IsWindow(life.hwnd))continue;
            // Closed ran on the Window's own stack. Wait for native HWND destruction
            // and return to the message loop before dropping this XAML tree's references.
            if(i){
                historyTransition_=nullptr;historyCompositor_=nullptr;historyFade_=nullptr;historySlide_=nullptr;
                historyList_=nullptr;ResetCalendar();historyRows_.clear();
                history_=nullptr;
            }else{
                chooseApp_=nullptr;chooseAppRow_=nullptr;settingNote_=nullptr;thermalCells_.clear();thermalStatus_=nullptr;
                StopSettingsMotion();settingsGeometry_.Reset();settingsNativeTracking_=false;settingsInputs_.clear();settingsAbout_=nullptr;settingsScroll_=nullptr;settingsAboutLabel_=nullptr;settingsHeaderHeight_=48;settingsAboutClosing_=false;
                thermalTable_=nullptr;settingsPage_=nullptr;settingsFitQueued_=false;settingsPreparing_=false;settings_=nullptr;
            }
            const bool reopen=life.reopenRequested;
            life={};
            TraceTime(i?"native History destroyed":"native Settings destroyed");
            if(reopen){if(i)History();else Settings();}
        }
    }
    void CloseDesktopWindow(unsigned i){
        auto const& target=i?history_:settings_;
        auto const& life=popupLife_[i];
        if(!target||life.closed)return;
        std::weak_ptr<int> guard=life.events;
        // '确定' does the same real close as the title bar. Let Click finish before destroying its window.
        target.DispatcherQueue().TryEnqueue([this,guard,i]{
            if(!guard.lock())return;
            auto closing=i?history_:settings_;
            if(closing&&!popupLife_[i].closed)closing.Close();
        });
    }
    X::Window Popup(std::wstring_view title,int width,int height,bool history){
        X::Window window;
        window.Title(hstring{title});
        auto appWindow=window.AppWindow();
        if(HICON icon=LoadIconW(exe_,MAKEINTRESOURCEW(101)))appWindow.SetIcon(UI::GetIconIdFromIcon(icon));
        window.SystemBackdrop(X::Media::MicaBackdrop());
        const auto hwnd=HostWindow(window);
        if(!hwnd)winrt::throw_hresult(E_FAIL);
        if(!history&&CanUseWarmGeometry()){
            const auto b=warmGeometry_.bounds;
            SetWindowPos(hwnd,nullptr,b.left,b.top,b.right-b.left,b.bottom-b.top,SWP_NOACTIVATE|SWP_NOZORDER);
        }else PositionPopup(hwnd,width,height);
        const auto index=unsigned(history);
        popupLife_[index]={hwnd,false,false,std::make_shared<int>(0)};
        SetWindowSubclass(hwnd,popup_minimum::Proc,2,index);
        if(!history)settingsNativeTracking_=SetWindowSubclass(hwnd,SettingsWndProc,1,reinterpret_cast<DWORD_PTR>(this))!=FALSE;
        std::weak_ptr<int> guard=alive_;
        window.Closed([this,guard,index,hwnd](auto&&,auto&&){
            if(!guard.lock())return;
            auto& life=popupLife_[index];
            if(life.hwnd!=hwnd)return;
            if(!index)StopSettingsMotion();
            life.closed=true;
            life.events.reset();
            TraceTime(index?"native History Closed event":"native Settings Closed event");
        });
        if(history)verifiedHistoryMaterial_=bool(window.SystemBackdrop().try_as<X::Media::MicaBackdrop>());
        else verifiedSettingsMaterial_=bool(window.SystemBackdrop().try_as<X::Media::MicaBackdrop>());
        return window;
    }
    void OpenDesktopWindow(X::Window const& window){
        // Let Windows display this ordinary top-level window directly.
        // QA leaves focus with the user's current window; production activates normally.
        if(qa_)window.AppWindow().Show(false);
        else window.Activate();
    }

    void ChangeRate(int next){if(!tb::validPeriod(next)||next==state_.refresh)return;state_.refresh=next;sampler_->setPeriod(next);BeginPreferences();}
    void ChangeCpuSource(bool b){if(state_.cpuFirstThread==b)return;state_.cpuFirstThread=b;sampler_->setHardwareMonitor(b);BeginPreferences();}
    static void Note(C::TextBlock const& note,std::wstring_view message){
        if(!note)return;
        note.Text(hstring{message});
        note.Visibility(message.empty()?X::Visibility::Collapsed:X::Visibility::Visible);
    }
    void BeginPreferences(){++prefsWanted_;Note(settingNote_,L"");ProgressPreferences();}
    void ProgressPreferences(){if(preferencesWorker_.valid()&&preferencesWorker_.wait_for(std::chrono::milliseconds(0))==std::future_status::ready){bool ok=false;try{ok=preferencesWorker_.get();}catch(...){}if(ok)prefsSaved_=prefsStarted_;else{prefsFailed_=prefsStarted_;Note(settingNote_,L"配置未保存");}}if(!preferencesWorker_.valid()&&prefsStarted_!=prefsWanted_){prefsStarted_=prefsWanted_;auto r=state_.refresh;auto a=state_.app;auto b=state_.cpuFirstThread;preferencesWorker_=DispatchBackground(wake_,[cfg=settingsData_,r,a=std::move(a),b]()mutable{return cfg.save(r,a,b);});}}
    void FitAppCaption(){
        if(!chooseApp_)return;
        auto caption=chooseApp_.Content().try_as<C::TextBlock>();if(!caption)return;
        const auto full=ResolvedApplication(state_.app);
        std::wstring text;
        if(tb::memory_action::builtin(state_.app))text=L"内存清理";
        else if(full.empty())text=L"选择应用";
        else {
            const auto pad=chooseApp_.Padding(),border=chooseApp_.BorderThickness();
            const auto width=chooseApp_.ActualWidth()-pad.Left-pad.Right-border.Left-border.Right-1;
            if(width<=1){auto sep=full.find_last_of(L"\\/");text=sep==full.npos?full:full.substr(sep+1);}
            else{
                // Measure with the same native text style at the active DPI. Never size the window.
                auto probe=fluent::Label(L"");auto fits=[&](const std::wstring& value){
                    probe.Text(hstring{value});probe.Measure({INFINITY,INFINITY});return probe.DesiredSize().Width<=width;};
                if(fits(full))text=full;
                else {
                    size_t lo=0,hi=full.size();
                    while(lo<hi){const auto mid=lo+(hi-lo)/2;auto start=mid;
                        if(IS_LOW_SURROGATE(full[start]))++start;
                        if(fits(L"…"+full.substr(start)))hi=mid;else lo=mid+1;}
                    if(lo<full.size()&&IS_LOW_SURROGATE(full[lo]))++lo;
                    text=L"…"+full.substr(lo);
                }
            }
        }
        if(caption.Text()!=text)caption.Text(hstring{text});
    }
    void UpdateAppChoice(){
        if(!chooseApp_)return;
        if(chooseAppRow_){
            auto columns=chooseAppRow_.ColumnDefinitions();const bool compact=tb::memory_action::builtin(state_.app);
            columns.GetAt(1).Width(compact?X::GridLength{1,X::GridUnitType::Star}:X::GridLength{112,X::GridUnitType::Pixel});
            columns.GetAt(2).Width(compact?X::GridLength{SettingsChoiceWidth,X::GridUnitType::Pixel}:X::GridLength{1,X::GridUnitType::Star});
        }
        const auto effective=ResolvedApplication(state_.app);
        SetName(chooseApp_,effective.empty()?std::wstring{L"选择双击打开的软件"}:L"更改双击打开的软件："+effective);
        if(!effective.empty())C::ToolTipService::SetToolTip(chooseApp_,box_value(hstring{effective}));
        if(!tb::memory_action::builtin(state_.app)){
            C::MenuFlyout actions;C::MenuFlyoutItem reset;reset.Text(L"恢复内置内存清理");
            std::weak_ptr<int> guard=popupLife_[0].events;
            reset.Click([this,guard](auto&&,auto&&){if(guard.lock()){state_.app=tb::ini_detail::defaultTarget;UpdateAppChoice();BeginPreferences();}});
            actions.Items().Append(reset);chooseApp_.ContextFlyout(actions);
        }else chooseApp_.ContextFlyout(nullptr);
        FitAppCaption();
    }
    void SelectApp(){
        ComReference<IFileOpenDialog> picker;
        if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,__uuidof(IFileOpenDialog),
            reinterpret_cast<void**>(picker.output())))||!picker)return;
        FILEOPENDIALOGOPTIONS options{};
        picker->GetOptions(&options);
        picker->SetOptions(options|FOS_FORCEFILESYSTEM|FOS_FILEMUSTEXIST|FOS_PATHMUSTEXIST|FOS_NODEREFERENCELINKS|FOS_NOCHANGEDIR);
        picker->SetTitle(L"选择双击打开的软件");
        COMDLG_FILTERSPEC filters[]={{L"程序或快捷方式",L"*.exe;*.lnk"}};
        picker->SetFileTypes(1,filters);
        std::weak_ptr<int> guard=popupLife_[0].events;
        if(FAILED(picker->Show(HostWindow(settings_)))||!guard.lock())return;
        ComReference<IShellItem> file;
        PWSTR owned{};
        if(FAILED(picker->GetResult(file.output()))||!file||FAILED(file->GetDisplayName(SIGDN_FILESYSPATH,&owned))||!owned)return;
        std::wstring selected=owned;CoTaskMemFree(owned);
        if(!IsPermittedApp(selected)){Note(settingNote_,L"请选择现有的 EXE 或快捷方式。");return;}
        state_.app=std::move(selected);
        UpdateAppChoice();BeginPreferences();
    }


#include "settings_details.inc"

    void Settings(){
        if(popupLife_[0].closed){popupLife_[0].reopenRequested=true;return;}
        if(!settings_){
            // Read storage off-thread. If first opening raced the initial read, let it
            // complete before choosing the visible size; never stall UI on a slow disk.
            if(!qa_&&thermalJournal_.Loading()&&(!settingsLogDeadline_||GetTickCount64()<settingsLogDeadline_)){
                if(!settingsLogDeadline_)settingsLogDeadline_=GetTickCount64()+80;
                settingsAwaitingLog_=true;return;
            }
            settingsAwaitingLog_=false;settingsLogDeadline_=0;
            settingsPreparing_=true;
            settings_=Popup(L"设置",InitialWidth,InitialHeight,false);
            // One list and one alignment for four settings; the title bar already names the window.
            C::StackPanel page;page.Padding({20,20,20,20});page.Spacing(8);
            // Override only the primary text in this window's Light dictionary.
            // Empty Dark / HighContrast dictionaries fall through to the native WinUI palette.
            auto settingsInk=X::Markup::XamlReader::Load(LR"xml(
<ResourceDictionary xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
 xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
  <ResourceDictionary.ThemeDictionaries>
    <ResourceDictionary x:Key="Light">
      <SolidColorBrush x:Key="TextFillColorPrimaryBrush" Color="#FF333333"/>
      <StaticResource x:Key="ComboBoxForeground" ResourceKey="TextFillColorPrimaryBrush"/>
      <StaticResource x:Key="ComboBoxForegroundPointerOver" ResourceKey="TextFillColorPrimaryBrush"/>
      <StaticResource x:Key="ComboBoxForegroundFocused" ResourceKey="TextFillColorPrimaryBrush"/>
      <StaticResource x:Key="ComboBoxForegroundFocusedPressed" ResourceKey="TextFillColorPrimaryBrush"/>
      <StaticResource x:Key="ComboBoxItemForeground" ResourceKey="TextFillColorPrimaryBrush"/>
      <StaticResource x:Key="ComboBoxItemForegroundPointerOver" ResourceKey="TextFillColorPrimaryBrush"/>
      <StaticResource x:Key="ComboBoxItemForegroundSelected" ResourceKey="TextFillColorPrimaryBrush"/>
      <StaticResource x:Key="ComboBoxItemForegroundSelectedUnfocused" ResourceKey="TextFillColorPrimaryBrush"/>
      <StaticResource x:Key="ComboBoxItemForegroundSelectedPointerOver" ResourceKey="TextFillColorPrimaryBrush"/>
      <StaticResource x:Key="ButtonForeground" ResourceKey="TextFillColorPrimaryBrush"/>
      <StaticResource x:Key="ButtonForegroundPointerOver" ResourceKey="TextFillColorPrimaryBrush"/>
    </ResourceDictionary>
    <ResourceDictionary x:Key="Dark"/>
    <ResourceDictionary x:Key="HighContrast"/>
  </ResourceDictionary.ThemeDictionaries>
  <Style x:Key="SettingsRowLabel" TargetType="TextBlock" BasedOn="{StaticResource BodyTextBlockStyle}">
    <Setter Property="Foreground" Value="{ThemeResource TextFillColorPrimaryBrush}"/>
  </Style>
  <Style x:Key="SettingsDetailHeading" TargetType="TextBlock" BasedOn="{StaticResource BodyStrongTextBlockStyle}">
    <Setter Property="Foreground" Value="{ThemeResource TextFillColorPrimaryBrush}"/>
  </Style>
  <Style x:Key="SettingsDetailCaption" TargetType="TextBlock" BasedOn="{StaticResource CaptionTextBlockStyle}">
    <Setter Property="Foreground" Value="{ThemeResource TextFillColorPrimaryBrush}"/>
  </Style>
  <Style x:Key="SettingsDetailSecondary" TargetType="TextBlock" BasedOn="{StaticResource CaptionTextBlockStyle}">
    <Setter Property="Foreground" Value="{ThemeResource TextFillColorSecondaryBrush}"/>
  </Style>
</ResourceDictionary>)xml").as<X::ResourceDictionary>();
            page.Resources(settingsInk);
            const auto rowLabel=settingsInk.Lookup(box_value(L"SettingsRowLabel")).as<X::Style>();

            C::StackPanel items;
            C::Border card;card.CornerRadius(SettingsCorners);SettingsId(card,L"SettingsCard");card.Child(items);page.Children().Append(card);
            auto resources=X::Application::Current().Resources();
            auto brush=[&](const wchar_t* name){
                const auto key=box_value(name);
                return resources.HasKey(key)?resources.Lookup(key).try_as<X::Media::Brush>():X::Media::Brush{nullptr};
            };
            if(auto fill=brush(L"CardBackgroundFillColorDefaultBrush"))card.Background(fill);
            if(auto stroke=brush(L"CardStrokeColorDefaultBrush")){card.BorderBrush(stroke);card.BorderThickness({1,1,1,1});}
            auto secondary=brush(L"TextFillColorSecondaryBrush");
            auto rule=brush(L"DividerStrokeColorDefaultBrush");
            auto appendRow=[&](C::Symbol symbol,std::wstring_view label,X::FrameworkElement input,bool first=false,bool widePath=false){
                if(!first&&rule){
                    C::Border divider;divider.Height(1);divider.Margin({46,0,14,0});divider.Background(rule);
                    items.Children().Append(divider);
                }
                C::Grid line;line.MinHeight(52);line.ColumnSpacing(12);line.Padding({14,5,14,5});
                fluent::Column(line,19);
                if(widePath){chooseAppRow_=line;fluent::Column(line,112);fluent::Column(line,1,X::GridUnitType::Star);}
                else {fluent::Column(line,1,X::GridUnitType::Star);fluent::Column(line,SettingsChoiceWidth);}
                C::Viewbox icon;icon.Width(16);icon.Height(16);
                C::SymbolIcon glyph(symbol);if(secondary)glyph.Foreground(secondary);icon.Child(glyph);
                X::Automation::AutomationProperties::SetAccessibilityView(icon,X::Automation::Peers::AccessibilityView::Raw);
                auto title=fluent::Label(label);title.Style(rowLabel);title.VerticalAlignment(X::VerticalAlignment::Center);
                title.TextWrapping(X::TextWrapping::Wrap);
                if(!widePath)settingsInputs_.push_back(input);
                input.HorizontalAlignment(X::HorizontalAlignment::Stretch);input.VerticalAlignment(X::VerticalAlignment::Center);
                fluent::Put(line,icon,0,0);fluent::Put(line,title,1,0);fluent::Put(line,input,2,0);
                items.Children().Append(line);
            };
            std::weak_ptr<int> guard=popupLife_[0].events;
            C::ComboBox boot;SetName(boot,L"开机启动");
            for(auto label:{L"关闭",L"管理员启动"})boot.Items().Append(box_value(label));
            const auto image=logon::Image();
            const std::wstring at=qa_?logonTest_.path:std::wstring{logon::Key};
            const bool readable=!qa_||logonTest_.owned;
            auto audit=std::make_shared<startup_cleanup::View>();if(!qa_)*audit=startup_cleanup::read(image);
            using BootCase=tb::cleanup_shape::StartupCase;
            const auto registration=qa_?(readable?logon::Get(image,at.c_str()):logon::State::failed):
               audit->mode==BootCase::off?logon::State::off:audit->mode==BootCase::scheduled?logon::State::scheduled:
               audit->mode==BootCase::legacyNormal?logon::State::legacy:logon::State::conflict;
            const auto selection=[](logon::State state){
                return state==logon::State::scheduled?1:state==logon::State::off?0:-1;
            };
            auto note=fluent::Label(L"",L"CaptionTextBlockStyle");note.TextWrapping(X::TextWrapping::Wrap);
            note.RegisterPropertyChangedCallback(X::UIElement::VisibilityProperty(),
                [this,guard](auto&&,auto&&){if(guard.lock())SettingsContentChanged();});
            note.Margin({46,0,14,8});
            Note(note,qa_?L"":startup_cleanup::note(*audit));
            boot.PlaceholderText(registration==logon::State::normal||registration==logon::State::admin||registration==logon::State::legacy?L"旧设置":L"不可用");
            if(!qa_&&startup_cleanup::recovery(*audit))boot.PlaceholderText(L"旧启动项");
            boot.SelectedIndex(selection(registration));
            boot.IsEnabled((!qa_&&startup_cleanup::recovery(*audit))||(readable&&registration!=logon::State::failed&&registration!=logon::State::conflict&&registration!=logon::State::other));
            auto muted=std::make_shared<bool>(false);
            boot.SelectionChanged([this,guard,muted,note,image,at,selection,audit](auto const& sender,auto&&){
                if(!guard.lock()||*muted)return;
                auto view=sender.template as<C::ComboBox>();
                const auto index=view.SelectedIndex();
                if(index<0||index>1)return;
                const auto desired=index==1?logon::State::scheduled:logon::State::off;
                std::wstring why;
                const bool fixing=!qa_&&startup_cleanup::recovery(*audit);
                if((fixing?startup_cleanup::repair(index==1,image,*audit,why):logon::Change(desired,image,at.c_str(),why))){
                    if(!qa_)*audit=startup_cleanup::read(image);Note(note,L"");SettingsContentChanged();return;}
                *muted=true;
                if(qa_)view.SelectedIndex(selection(logon::Get(image,at.c_str())));
                else{*audit=startup_cleanup::read(image);const auto mode=audit->mode;view.SelectedIndex(mode==BootCase::scheduled?1:mode==BootCase::off?0:-1);
                    view.IsEnabled(mode!=BootCase::error&&mode!=BootCase::unknown);if(startup_cleanup::recovery(*audit))view.PlaceholderText(L"旧启动项");}
                *muted=false;
                if(!why.empty()){Note(note,why);return;}
                Note(note,index&&logon::Command(image,desired).empty()?L"启动路径过长或含不支持的字符。":L"无法更改 Windows 启动项。");
            });
            appendRow(C::Symbol::Play,L"开机启动",boot,true);items.Children().Append(note);
            C::ComboBox rate;
            SetName(rate,L"更新速度");
            for(const auto& choice:refresh_rate::Choices)rate.Items().Append(box_value(hstring{choice.label}));
            for(size_t i=0;i<refresh_rate::Choices.size();++i)
                if(refresh_rate::Choices[i].ms==unsigned(state_.refresh))rate.SelectedIndex(int(i));
            rate.SelectionChanged([this,guard](auto const& sender,auto&&){
                auto index=sender.template as<C::ComboBox>().SelectedIndex();
                if(!guard.lock()||index<0||size_t(index)>=refresh_rate::Choices.size())return;
                const auto next=int(refresh_rate::Choices[size_t(index)].ms);
                if(next!=state_.refresh)ChangeRate(next);
            });
            appendRow(C::Symbol::Refresh,L"更新速度",rate);
            C::ComboBox loadSource;
            SetName(loadSource,L"CPU 使用率来源");
            for(auto label:{L"系统总量",L"硬件监控"})loadSource.Items().Append(box_value(label));
            loadSource.SelectedIndex(state_.cpuFirstThread?1:0);
            loadSource.SelectionChanged([this,guard](auto const& sender,auto&&){
                const auto index=sender.template as<C::ComboBox>().SelectedIndex();
                if(guard.lock()&&index>=0&&index<=1&&(index==1)!=state_.cpuFirstThread)ChangeCpuSource(index==1);
            });
            appendRow(C::Symbol::Manage,L"CPU 使用率来源",loadSource);
            chooseApp_=C::Button();chooseApp_.HorizontalContentAlignment(X::HorizontalAlignment::Left);
             auto appCaption=fluent::Label(L"");appCaption.TextWrapping(X::TextWrapping::NoWrap);chooseApp_.Content(appCaption);
             chooseApp_.SizeChanged([this,guard](auto&&,auto&&){if(guard.lock())FitAppCaption();});
            chooseApp_.Click([this,guard](auto&&,auto&&){if(guard.lock())SelectApp();});
            appendRow(C::Symbol::OpenFile,L"双击打开的软件",chooseApp_,false,true);UpdateAppChoice();
            settingNote_=fluent::Label(L"",L"CaptionTextBlockStyle");settingNote_.TextWrapping(X::TextWrapping::Wrap);
            settingNote_.RegisterPropertyChangedCallback(X::UIElement::VisibilityProperty(),
                [this,guard](auto&&,auto&&){if(guard.lock())SettingsContentChanged();});
            Note(settingNote_,prefsFailed_&&prefsFailed_==prefsWanted_?L"保存失败，请检查程序目录的写入权限。":L"");
            page.Children().Append(settingNote_);
            settingsPage_=page;
            AddSettingsDetails(page);
            page.VerticalAlignment(X::VerticalAlignment::Top);
            page.HorizontalAlignment(X::HorizontalAlignment::Stretch);
            C::ScrollViewer scroll;scroll.HorizontalScrollMode(C::ScrollMode::Disabled);
            scroll.VerticalScrollBarVisibility(C::ScrollBarVisibility::Auto);
            scroll.HorizontalContentAlignment(X::HorizontalAlignment::Stretch);
            scroll.VerticalContentAlignment(X::VerticalAlignment::Top);
            settingsScroll_=scroll;SettingsId(scroll,L"SettingsScrollable");
            page.SizeChanged([this,guard](auto&&,auto&&){if(guard.lock())QueueSettingsFit();});
            page.Loaded([this,guard](auto&&,auto&&){
                if(!guard.lock())return;
                if(auto xr=settingsPage_.XamlRoot())xr.Changed([this,guard](auto&&,auto&&){if(guard.lock())QueueSettingsFit();});
                // Finish this new window's Loaded sequence first: native ComboBox templates
                // resolve their collapsed visuals as the children receive Loaded.
                settings_.DispatcherQueue().TryEnqueue(UI::Dispatching::DispatcherQueuePriority::Low,[this,guard]{
                    if(!guard.lock())return;
                    for(auto& c:settingsInputs_)c.ClearValue(X::FrameworkElement::MaxHeightProperty());
                    settingsAbout_.ClearValue(X::FrameworkElement::MaxHeightProperty());
                    settingsPreparing_=false;QueueSettingsFit();
                });
            });
            scroll.SizeChanged([this,guard](auto&&,auto&&){if(guard.lock())QueueSettingsFit();});
            scroll.HorizontalScrollBarVisibility(C::ScrollBarVisibility::Disabled);
            scroll.Content(page);AllowNarrowViewport(scroll,page,popup_minimum::SettingsWidth);settings_.Content(scroll);
            const bool common=note.Visibility()==X::Visibility::Collapsed&&settingNote_.Visibility()==X::Visibility::Collapsed;
            const bool fast=common&&WarmRectMatchesHiddenWindow(HostWindow(settings_));
            PrepareSettingsMeasure(fast);
            if(!fast)FitSettings(true); // uncommon fonts, custom chrome, errors or an invalidated monitor
            // Build the native content at its final client size ahead of the one normal Activate.
            RECT client{};GetClientRect(HostWindow(settings_),&client);
            const float scale=GetDpiForWindow(HostWindow(settings_))/96.f;
            if(scale>0&&client.right>0&&client.bottom>0){
                winrt::Windows::Foundation::Size available{client.right/scale,client.bottom/scale};
                scroll.Measure(available);scroll.Arrange({0,0,available.Width,available.Height});scroll.UpdateLayout();
            }
            if(qa_)Trace(fast?"settings plan: warm; no synchronous page measure\n":"settings plan: cold; native measure\n");
        }
        OpenDesktopWindow(settings_);
    }

    static int Group(int day,int method){
        if(method==0)return day;
        if(method==1){
            SYSTEMTIME t{};t.wYear=day/10000;t.wMonth=day/100%100;t.wDay=day%100;
            FILETIME f{};if(!SystemTimeToFileTime(&t,&f)||!FileTimeToSystemTime(&f,&t))return day;
            ULARGE_INTEGER tick{};tick.LowPart=f.dwLowDateTime;tick.HighPart=f.dwHighDateTime;
            tick.QuadPart-=uint64_t((t.wDayOfWeek+6)%7)*864000000000ULL;
            f.dwLowDateTime=tick.LowPart;f.dwHighDateTime=tick.HighPart;
            if(!FileTimeToSystemTime(&f,&t))return day;
            return 10000*t.wYear+100*t.wMonth+t.wDay;
        }
        if(method==2)return day/100*100+1;
        if(method==3)return day/10000*10000+(((day/100%100-1)/3)*3+1)*100+1;
        return day/10000*10000+101;
    }
    static std::wstring HistoryDate(int date,int period) {
        if(period==4)return std::to_wstring(date/10000)+L" 年";
        if(period==3)return std::to_wstring(date/10000)+L" 第 "+std::to_wstring((date/100%100-1)/3+1)+L" 季度";
        auto s=DateText(date);
        if(period==2){s.resize(7);return s;}
        return period==1?s+L" 起":s;
    }

    static std::wstring DirectionAmount(Bytes direction,Bytes unknown){
        if(!unknown)return Amount(direction);
        return direction?L"≥ "+Amount(direction):L"—";
    }
    static std::vector<HistoryRow> MakeRows(std::map<int,Traffic> const& measured,int period,bool logarithmic){
        std::map<int,Traffic> grouped;
        Bytes maximum=1;
        for(auto const& [day,delta]:measured){
            auto& d=grouped[Group(day,period)];
            AddTraffic(d,delta);
            maximum=(std::max)(maximum,Total(d));
        }
        if(grouped.empty())return {{{L"暂时没有流量记录",L"",L"",L""},0,true}};
        std::vector<HistoryRow> rows;
        rows.reserve(grouped.size());
        const double logMax=std::log1p(double(maximum));
        for(auto i=grouped.rbegin();i!=grouped.rend();++i) {
            auto const [day,d]=*i;
            const Bytes sum=Total(d);
            const double fraction=logarithmic?std::log1p(double(sum))/logMax:double(sum)/double(maximum);
            rows.push_back({{HistoryDate(day,period),DirectionAmount(d.upload,d.undirected),DirectionAmount(d.download,d.undirected),Amount(sum)},fraction,false,history_calendar::Band(sum)});
        }
        return rows;
    }
    void CaptureOpenedHistory(){
        // Snapshot only when constructing a genuinely new History window. The
        // sampler and durable ledger stay live, independently of this view.
        state_.traffic.clear();
        if(sampler_){
            auto raw=sampler_->rows();
            for(auto const& [day,bytes]:raw)state_.traffic.emplace(int(day),Traffic{bytes.up,bytes.down,0});
        }
        displayedHistoryPeriod_=displayedHistoryScale_=-1;
    }
    void RequestHistory(){
        if(!historyList_||popupLife_[1].closed)return;
        if(period_==displayedHistoryPeriod_&&sizeMode_==displayedHistoryScale_)return;
        // Only the user's filter/scale selection can replace this projection.
        // Prepare the initial collection before activation, not on a later tick.
        auto rows=MakeRows(state_.traffic,period_,bool(sizeMode_));
        std::vector<winrt::Windows::Foundation::IInspectable> indexes;indexes.reserve(rows.size());
        for(uint32_t i=0;i<rows.size();++i)indexes.push_back(box_value(i));
        auto source=winrt::single_threaded_observable_vector<winrt::Windows::Foundation::IInspectable>(std::move(indexes));
        historyRows_=std::move(rows);historyContainers_=0;
        historyList_.ItemsSource(source);
        displayedHistoryPeriod_=period_;displayedHistoryScale_=sizeMode_;
    }
    void BindHistoryList(){
        historyList_.ItemTemplate(X::Markup::XamlReader::Load(LR"xml(
<DataTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation">
  <Grid MinHeight="37" Padding="9,0,31,0">
    <Grid.ColumnDefinitions>
      <ColumnDefinition Width="100"/><ColumnDefinition Width="76"/><ColumnDefinition Width="76"/><ColumnDefinition Width="76"/><ColumnDefinition Width="*"/>
    </Grid.ColumnDefinitions>
    <TextBlock VerticalAlignment="Center" TextTrimming="CharacterEllipsis"/>
    <TextBlock Grid.Column="1" TextAlignment="Right" VerticalAlignment="Center"/>
    <TextBlock Grid.Column="2" TextAlignment="Right" VerticalAlignment="Center"/>
    <TextBlock Grid.Column="3" TextAlignment="Right" VerticalAlignment="Center"/>
    <Grid Grid.Column="4" Margin="16,0,0,0" Height="10" VerticalAlignment="Center"
          AutomationProperties.Name="该时段的总流量">
      <Grid.ColumnDefinitions><ColumnDefinition Width="*"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
      <Border Grid.Column="0" CornerRadius="2.5"/>
    </Grid>
  </Grid>
</DataTemplate>)xml").as<X::DataTemplate>());
        std::weak_ptr<int> guard=popupLife_[1].events;
        historyList_.ContainerContentChanging([this,guard](C::ListViewBase const&,C::ContainerContentChangingEventArgs const& args){
            if(!guard.lock()||args.InRecycleQueue())return;
            auto item=args.ItemContainer();
            auto root=item.ContentTemplateRoot().try_as<C::Grid>();
            if(!root)return;
            const auto index=winrt::unbox_value_or<uint32_t>(args.Item(),UINT32_MAX);
            if(index>=historyRows_.size())return;
            item.HorizontalContentAlignment(X::HorizontalAlignment::Stretch);item.Padding({0,0,0,0});
            const auto& row=historyRows_[index];
            auto children=root.Children();
            for(uint32_t i=0;i<4;i++)children.GetAt(i).as<C::TextBlock>().Text(hstring{row.text[i]});
            C::Grid::SetColumnSpan(children.GetAt(0).as<C::TextBlock>(),row.empty?5:1);
            auto chart=children.GetAt(4).as<C::Grid>();
            const double fraction=std::clamp(row.chart,0.,1.);
            chart.Visibility(row.empty||fraction==0?X::Visibility::Collapsed:X::Visibility::Visible);
            chart.ColumnDefinitions().GetAt(0).Width({fraction,X::GridUnitType::Star});
            chart.ColumnDefinitions().GetAt(1).Width({1.-fraction,X::GridUnitType::Star});
            chart.Children().GetAt(0).as<C::Border>().Background(CalendarBrush(calendarColors_[row.band]));
            args.Handled(true);
            if(qa_ && (++historyContainers_==1||historyContainers_%100==0)){
                char msg[96];snprintf(msg,sizeof msg,"history WinUI row realized #%u",historyContainers_);TraceTime(msg);
            }
        });
    }

    C::Grid TableRow(const std::array<std::wstring,4>& values,X::FrameworkElement chart){
        C::Grid layout;layout.Padding({9,0,9,0});layout.MinHeight(chart?37:34);
        fluent::Column(layout,100);fluent::Column(layout,76);fluent::Column(layout,76);fluent::Column(layout,76);
        fluent::Column(layout,1,X::GridUnitType::Star);
        for(int i=0;i<4;i++){
            auto text=fluent::Label(values[i],chart?L"BodyTextBlockStyle":L"BodyStrongTextBlockStyle");
            text.VerticalAlignment(X::VerticalAlignment::Center);
            text.TextAlignment(i?X::TextAlignment::Right:X::TextAlignment::Left);
            fluent::Put(layout,text,i,0);
        }
        if(!chart){auto header=fluent::Label(L"图表",L"BodyStrongTextBlockStyle");header.VerticalAlignment(X::VerticalAlignment::Center);chart=header;}
        chart.Margin({16,0,0,0});fluent::Put(layout,chart,4,0);return layout;
    }
    void StopHistoryTransition() noexcept {
        if(!historyTransition_)return;
        try{
            historyTransition_.StopAnimation(historyFade_);historyTransition_.StopAnimation(historySlide_);
            historyTransition_.Opacity(1.f);historyTransition_.Translation({0.f,0.f,0.f});
        }catch(...){}
        historyTransition_=nullptr;
    }
    void SwitchHistoryPage(X::UIElement const& incoming,X::UIElement const& outgoing){
        if(incoming.Visibility()==X::Visibility::Visible)return;
        StopHistoryTransition();
        outgoing.Visibility(X::Visibility::Collapsed);
        incoming.Visibility(X::Visibility::Visible);
        TraceTime("history page changed");
        if(!SystemAnimations())return;
        try{
            using namespace std::chrono_literals;
            const auto compositor=H::ElementCompositionPreview::GetElementVisual(incoming).Compositor();
            if(!historyFade_||compositor!=historyCompositor_){
                const auto exit=compositor.CreateCubicBezierEasingFunction({0.19f,0.68f},{0.28f,1.f});
                auto fade=compositor.CreateScalarKeyFrameAnimation();
                fade.Target(L"Opacity");fade.Duration(150ms);fade.InsertKeyFrame(0.f,0.50f);fade.InsertKeyFrame(1.f,1.f,exit);
                auto slide=compositor.CreateVector3KeyFrameAnimation();
                slide.Target(L"Translation");slide.Duration(160ms);slide.InsertKeyFrame(0.f,{0.f,6.f,0.f});slide.InsertKeyFrame(1.f,{0.f,0.f,0.f},exit);
                historyCompositor_=compositor;historyFade_=fade;historySlide_=slide;
            }
            historyTransition_=incoming;
            incoming.StartAnimation(historyFade_);incoming.StartAnimation(historySlide_);
            TraceTime("history page compositor started");
        }catch(...){StopHistoryTransition();TraceTime("history page motion unavailable");}
    }

    static X::Media::SolidColorBrush CalendarBrush(uint32_t rgb){
        return X::Media::SolidColorBrush(winrt::Microsoft::UI::ColorHelper::FromArgb(255,uint8_t(rgb>>16),uint8_t(rgb>>8),uint8_t(rgb)));
    }
    static constexpr uint32_t calendarColors_[5]={0x00b9e8,0x80c366,0xffd733,0xff6049,0xb31b05};
    struct CalendarCell {
        C::Border plate{nullptr},mark{nullptr};
        C::TextBlock number{nullptr};
        int day{};
        Traffic last{};
    };
    std::array<CalendarCell,42> calendarCells_{};
    C::ComboBox calYear_{nullptr},calMonth_{nullptr};
    C::Button calPrev_{nullptr},calNext_{nullptr};
    C::TextBlock monthTotal_{nullptr};
    int calendarMonth_{},calendarMinYear_{},calendarMaxYear_{},calendarToday_{};
    bool changingCalendar_{};
    ULONGLONG nextCalendarRefresh_{};
    void ResetCalendar(){
        for(auto& cell:calendarCells_)cell=CalendarCell{};
        calYear_=nullptr;calMonth_=nullptr;calPrev_=nullptr;calNext_=nullptr;monthTotal_=nullptr;
        calendarMinYear_=calendarMaxYear_=calendarToday_=0;
    }
    void RefreshCalendar(int requested=0){
        if(!monthTotal_||changingCalendar_)return;
        changingCalendar_=true;
        const int today=Today();
        const int minYear=state_.traffic.empty()?today/10000:std::min(today/10000,state_.traffic.begin()->first/10000);
        const int maxYear=today/10000;
        const bool newYears=calendarMinYear_!=minYear||calendarMaxYear_!=maxYear;
        if(newYears){
            calendarMinYear_=minYear;calendarMaxYear_=maxYear;
            calYear_.Items().Clear();
            for(int y=minYear;y<=maxYear;++y)calYear_.Items().Append(box_value(hstring{std::to_wstring(y)}));
        }
        const int ym=std::clamp(requested?requested:(calendarMonth_?calendarMonth_:today/100),minYear*100+1,maxYear*100+12);
        const bool redraw=calendarToday_!=today||calendarMonth_!=ym;
        calendarMonth_=ym;calendarToday_=today;
        if(calYear_.SelectedIndex()!=ym/100-minYear)calYear_.SelectedIndex(ym/100-minYear);
        if(calMonth_.SelectedIndex()!=ym%100-1)calMonth_.SelectedIndex(ym%100-1);
        calPrev_.IsEnabled(ym>minYear*100+1);calNext_.IsEnabled(ym<maxYear*100+12);
        Traffic sum{};
        for(int i=0;i<42;++i){
            auto& cell=calendarCells_[i];
            const int day=history_calendar::DayAt(ym,i);
            if(redraw){
                cell.day=day;
                cell.number.Text(day?hstring{std::to_wstring(day%100)}:hstring{});
                cell.plate.BorderThickness(day==today?X::Thickness{1.5,1.5,1.5,1.5}:X::Thickness{0,0,0,0});
            }
            auto at=state_.traffic.find(day);
            const auto d=at!=state_.traffic.end()?at->second:Traffic{};
            AddTraffic(sum,d);
            if(!redraw&&d.upload==cell.last.upload&&d.download==cell.last.download&&d.undirected==cell.last.undirected)continue;
            cell.last=d;
            cell.mark.Visibility(Total(d)?X::Visibility::Visible:X::Visibility::Collapsed);
            if(Total(d))cell.mark.Background(CalendarBrush(calendarColors_[history_calendar::Band(Total(d))]));
            if(day){
                auto tip=DateText(day)+L"\n上传："+DirectionAmount(d.upload,d.undirected)+L"\n下载："+DirectionAmount(d.download,d.undirected)+L"\n总流量："+Amount(Total(d));
                SetName(cell.plate,tip.c_str());
                C::ToolTipService::SetToolTip(cell.plate,box_value(hstring{tip}));
            }else{
                SetName(cell.plate,L"");
                C::ToolTipService::SetToolTip(cell.plate,nullptr);
            }
        }
        auto total=L"当前月总流量："+Amount(Total(sum))+L"（上传："+DirectionAmount(sum.upload,sum.undirected)+L"，下载："+DirectionAmount(sum.download,sum.undirected)+L"）";
        if(monthTotal_.Text()!=hstring{total})monthTotal_.Text(hstring{total});
        changingCalendar_=false;
    }
    C::Grid CalendarPage(){
        std::weak_ptr<int> guard=popupLife_[1].events;
        C::Grid page;page.RowSpacing(10);fluent::Row(page);fluent::Row(page);
        C::StackPanel nav;nav.Orientation(C::Orientation::Horizontal);nav.Spacing(8);
        auto addLabel=[&](const wchar_t* s){
            auto label=fluent::Label(s,L"CaptionTextBlockStyle");label.VerticalAlignment(X::VerticalAlignment::Center);nav.Children().Append(label);
        };
        calYear_=C::ComboBox{};calYear_.MinWidth(74);SetName(calYear_,L"年份");
        calMonth_=C::ComboBox{};calMonth_.MinWidth(62);SetName(calMonth_,L"月份");
        for(int m=1;m<=12;++m)calMonth_.Items().Append(box_value(hstring{std::to_wstring(m)}));
        addLabel(L"年：");nav.Children().Append(calYear_);addLabel(L"月：");nav.Children().Append(calMonth_);
        C::StackPanel arrows;arrows.Orientation(C::Orientation::Horizontal);arrows.Spacing(4);
        arrows.VerticalAlignment(X::VerticalAlignment::Center);
        nav.Children().Append(arrows);
        auto jump=[&](const wchar_t* name,int by){
            auto b=Action(L"本月");b.Padding({8,4,8,4});
            b.VerticalAlignment(X::VerticalAlignment::Center);
            if(by){
                // Original arrow outline compiled into the EXE; no asset lookup on disk.
                // Keep the exact curved path and fit the complete outline into 12 DIP before mirroring.
                const auto icon=X::Markup::XamlReader::Load(
                    LR"(<PathIcon xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" Data="M4.21664,0.77735 L4.24357,0.80277 L8.40136,4.96055 C8.96347,5.52266 8.97518,6.42675 8.43649,7.00311 L8.40136,7.03945 L4.24357,11.19723 C4.13532,11.30549 3.99747,11.36611 3.85607,11.37910 L3.81744,11.38146 L3.77875,11.38146 C3.62402,11.37674 3.47071,11.31533 3.35261,11.19723 C3.11537,10.95999 3.10690,10.58061 3.32719,10.33321 L3.35261,10.30628 L7.21342,6.44548 C7.45066,6.20823 7.45913,5.82885 7.23884,5.58145 L7.21342,5.55452 L3.35261,1.69372 C3.10658,1.44769 3.10658,1.04880 3.35261,0.80277 C3.47124,0.68414 3.62539,0.62271 3.78082,0.61848 L3.81968,0.61861 C3.96213,0.62346 4.10325,0.67638 4.21664,0.77735 Z"/>)").as<C::PathIcon>();
                icon.Width(12);icon.Height(12);icon.RenderTransformOrigin({0.5f,0.5f});
                if(by<0){X::Media::ScaleTransform mirror;mirror.ScaleX(-1);icon.RenderTransform(mirror);}
                b.MinWidth(0);b.MinHeight(0);b.Width(28);b.Height(28);b.Padding({0,0,0,0});
                b.HorizontalContentAlignment(X::HorizontalAlignment::Center);
                b.VerticalContentAlignment(X::VerticalAlignment::Center);
                b.Content(icon);
            }
            SetName(b,name);
            C::ToolTipService::SetToolTip(b,box_value(hstring{name}));
            b.Click([this,guard,by](auto&&,auto&&){if(guard.lock())RefreshCalendar(by?history_calendar::Shift(calendarMonth_,by):Today()/100);});
            (by?arrows:nav).Children().Append(b);return b;
        };
        calPrev_=jump(L"上个月",-1);calNext_=jump(L"下个月",1);jump(L"返回本月",0);
        auto selection=[this,guard](auto&&,auto&&){
            if(!guard.lock()||changingCalendar_||calYear_.SelectedIndex()<0||calMonth_.SelectedIndex()<0)return;
            RefreshCalendar((calendarMinYear_+calYear_.SelectedIndex())*100+calMonth_.SelectedIndex()+1);
        };
        calYear_.SelectionChanged(selection);calMonth_.SelectionChanged(selection);
        fluent::Put(page,nav,0,0);

        C::Grid card;card.RowSpacing(9);card.ColumnSpacing(14);card.Padding({10,10,10,12});
        card.Background(CalendarBrush(0xffffff));card.CornerRadius({8,8,8,8});
        fluent::Column(card,364);fluent::Column(card,1,X::GridUnitType::Star);
        fluent::Row(card);fluent::Row(card);
        C::Grid month;month.CornerRadius({5,5,5,5});
        for(int i=0;i<7;++i){fluent::Column(month,1,X::GridUnitType::Star);fluent::Row(month,X::GridUnitType::Pixel,i?43:34);}
        const wchar_t* weekdays[]={L"一",L"二",L"三",L"四",L"五",L"六",L"日"};
        for(int i=0;i<7;++i){
            C::Border head;head.Background(CalendarBrush(i>=5?0xd95656:i%2?0x016bbf:0x015497));
            auto label=fluent::Label(weekdays[i],L"CaptionTextBlockStyle");label.Foreground(CalendarBrush(0xffffff));label.FontSize(15);
            label.HorizontalAlignment(X::HorizontalAlignment::Center);label.VerticalAlignment(X::VerticalAlignment::Center);
            head.Child(label);fluent::Put(month,head,i,0);
        }
        for(int i=0;i<42;++i){
            auto& cell=calendarCells_[i];
            const int col=i%7,row=i/7+1;
            const bool weekend=col>=5,odd=(col+row)%2;
            cell.plate=C::Border{};cell.plate.Background(CalendarBrush(weekend?(odd?0xfaeaea:0xfcf2f2):(odd?0xe2f1fe:0xecf6fe)));
            cell.plate.BorderBrush(CalendarBrush(weekend?0xda5b5b:0x0185ee));
            cell.number=fluent::Label(L"",L"CaptionTextBlockStyle");cell.number.FontSize(15);cell.number.Foreground(CalendarBrush(weekend?0x831d1c:0x00396b));
            cell.number.HorizontalAlignment(X::HorizontalAlignment::Center);
            cell.mark=C::Border{};cell.mark.Width(13);cell.mark.Height(13);cell.mark.CornerRadius({1,1,1,1});
            cell.mark.HorizontalAlignment(X::HorizontalAlignment::Center);cell.mark.Visibility(X::Visibility::Collapsed);
            C::StackPanel lines;lines.VerticalAlignment(X::VerticalAlignment::Center);lines.Spacing(2);lines.Children().Append(cell.number);lines.Children().Append(cell.mark);
            cell.plate.Child(lines);fluent::Put(month,cell.plate,col,row);
        }
        fluent::Put(card,month,0,0);
        C::StackPanel legend;legend.Spacing(7);legend.Margin({0,8,0,0});
        auto caption=fluent::Label(L"图例",L"CaptionTextBlockStyle");caption.Foreground(CalendarBrush(0x00396b));legend.Children().Append(caption);
        const wchar_t* ranges[]={L"0–1 GB",L"1–10 GB",L"10–100 GB",L"100 GB–1 TB",L"1 TB 以上"};
        for(unsigned i=0;i<5;++i){
            C::StackPanel line;line.Orientation(C::Orientation::Horizontal);line.Spacing(5);
            C::Border dot;dot.Width(11);dot.Height(11);dot.CornerRadius({1,1,1,1});dot.VerticalAlignment(X::VerticalAlignment::Center);dot.Background(CalendarBrush(calendarColors_[i]));
            auto label=fluent::Label(ranges[i],L"CaptionTextBlockStyle");label.Foreground(CalendarBrush(0x00396b));
            line.Children().Append(dot);line.Children().Append(label);legend.Children().Append(line);
        }
        fluent::Put(card,legend,1,0);
        monthTotal_=fluent::Label(L"",L"CaptionTextBlockStyle");monthTotal_.Foreground(CalendarBrush(0x00396b));monthTotal_.FontSize(14);monthTotal_.TextWrapping(X::TextWrapping::Wrap);
        C::Grid::SetColumnSpan(monthTotal_,2);fluent::Put(card,monthTotal_,0,1);fluent::Put(page,card,0,1);
        RefreshCalendar();return page;
    }

    // The standard configuration has no horizontal scroll. Only a work area
    // narrower than the usable client minimum needs it; this never resizes the HWND.
    static void AllowNarrowViewport(C::ScrollViewer const& scroll,X::FrameworkElement const& content,double minWidth){
        content.MinWidth(minWidth);
        scroll.SizeChanged([minWidth](auto const& sender,X::SizeChangedEventArgs const& e){
            const auto v=sender.template as<C::ScrollViewer>();
            const bool narrow=e.NewSize().Width+0.5<minWidth;
            const auto mode=narrow?C::ScrollMode::Enabled:C::ScrollMode::Disabled;
            if(v.HorizontalScrollMode()!=mode){
                v.HorizontalScrollMode(mode);
                v.HorizontalScrollBarVisibility(narrow?C::ScrollBarVisibility::Auto:C::ScrollBarVisibility::Disabled);
            }
        });
    }
    void History(){
        if(popupLife_[1].closed){popupLife_[1].reopenRequested=true;return;}
        if(!history_){
            CaptureOpenedHistory();
            history_=Popup(L"历史流量统计",552,588,true);
            C::Grid page;page.Padding({22,18,0,16});page.RowSpacing(12);
            fluent::Row(page);fluent::Row(page,X::GridUnitType::Star);fluent::Row(page);
            C::SelectorBar tabs;tabs.Margin({0,0,22,0});
            C::SelectorBarItem list,calendar;
            list.Text(L"列表视图");list.Icon(C::SymbolIcon(C::Symbol::List));
            calendar.Text(L"日历视图");calendar.Icon(C::SymbolIcon(C::Symbol::Calendar));
            tabs.Items().Append(list);tabs.Items().Append(calendar);tabs.SelectedItem(historyCalendar_?calendar:list);
            fluent::Put(page,tabs,0,0);
            C::Grid content;content.RowSpacing(8);
            fluent::Row(content);fluent::Row(content);fluent::Row(content,X::GridUnitType::Star);
            C::StackPanel filters;filters.Margin({0,0,22,0});filters.Orientation(C::Orientation::Horizontal);filters.Spacing(8);
            auto label=[&](std::wstring_view s){
                auto t=fluent::Label(s,L"CaptionTextBlockStyle");t.VerticalAlignment(X::VerticalAlignment::Center);filters.Children().Append(t);
            };
            label(L"统计方式：");
            C::ComboBox period;period.MinWidth(105);SetName(period,L"统计方式");
            for(auto s:{L"日视图",L"周视图",L"月视图",L"季度视图",L"年视图"})period.Items().Append(box_value(s));
            period.SelectedIndex(period_);
            std::weak_ptr<int> guard=popupLife_[1].events;
            period.SelectionChanged([this,guard](auto const& sender,auto&&){
                auto period=sender.template as<C::ComboBox>();
                if(guard.lock()&&period.SelectedIndex()>=0){period_=period.SelectedIndex();if(!period.IsDropDownOpen())RequestHistory();}
            });
            period.DropDownClosed([this,guard](auto&&,auto&&){if(guard.lock())RequestHistory();});
            filters.Children().Append(period);
            label(L"图表显示比例：");
            C::ComboBox mode;mode.MinWidth(111);SetName(mode,L"图表显示比例");
            mode.Items().Append(box_value(L"线性比例"));mode.Items().Append(box_value(L"对数比例"));
            mode.SelectedIndex(sizeMode_);
            mode.SelectionChanged([this,guard](auto const& sender,auto&&){
                auto mode=sender.template as<C::ComboBox>();
                if(guard.lock()&&mode.SelectedIndex()>=0){sizeMode_=mode.SelectedIndex();if(!mode.IsDropDownOpen())RequestHistory();}
            });
            mode.DropDownClosed([this,guard](auto&&,auto&&){if(guard.lock())RequestHistory();});
            filters.Children().Append(mode);fluent::Put(content,filters,0,0);
            auto headings=TableRow({L"日期",L"上传",L"下载",L"总流量"},nullptr);
            headings.Margin({0,0,22,0});fluent::Put(content,headings,0,1);
            // The list viewport reaches the client edge. Leave breathing room in the cells,
            // not around the Scroller itself, so its native thin thumb stays at the edge.
            historyList_=C::ListView{};historyList_.SelectionMode(C::ListViewSelectionMode::None);
            C::ScrollViewer::SetHorizontalScrollMode(historyList_,C::ScrollMode::Disabled);
            C::ScrollViewer::SetHorizontalScrollBarVisibility(historyList_,C::ScrollBarVisibility::Disabled);
            C::ScrollViewer::SetVerticalScrollMode(historyList_,C::ScrollMode::Enabled);
            C::ScrollViewer::SetVerticalScrollBarVisibility(historyList_,C::ScrollBarVisibility::Auto);
            SetName(historyList_,L"历史流量列表");BindHistoryList();
            fluent::Put(content,historyList_,0,2);fluent::Put(page,content,0,1);
            C::ScrollViewer calendarPage;calendarPage.VerticalScrollBarVisibility(C::ScrollBarVisibility::Auto);calendarPage.HorizontalScrollMode(C::ScrollMode::Disabled);calendarPage.HorizontalContentAlignment(X::HorizontalAlignment::Stretch);calendarPage.Content(CalendarPage());calendarPage.Margin({0,0,22,0});calendarPage.Visibility(historyCalendar_?X::Visibility::Visible:X::Visibility::Collapsed);
            if(historyCalendar_)content.Visibility(X::Visibility::Collapsed);
            fluent::Put(page,calendarPage,0,1);
            tabs.SelectionChanged([this,list,calendar,content,calendarPage,guard](C::SelectorBar const& sender,auto&&){
                if(!guard.lock())return;
                const auto current=sender.SelectedItem();
                if(current==calendar){historyCalendar_=true;RefreshCalendar();SwitchHistoryPage(calendarPage,content);}
                else if(current==list){historyCalendar_=false;SwitchHistoryPage(content,calendarPage);}
            });
            C::Grid footer;footer.Margin({0,0,22,0});fluent::Column(footer,1,X::GridUnitType::Star);fluent::Column(footer,1,X::GridUnitType::Auto);
            auto done=Action(L"确定");done.MinWidth(76);
            done.Click([this,guard](auto&&,auto&&){if(guard.lock())CloseDesktopWindow(1);});
            fluent::Put(footer,done,1,0);fluent::Put(page,footer,0,2);
            RequestHistory();
            C::ScrollViewer narrow; narrow.HorizontalScrollMode(C::ScrollMode::Disabled);
            narrow.HorizontalScrollBarVisibility(C::ScrollBarVisibility::Disabled);
            narrow.VerticalScrollMode(C::ScrollMode::Disabled);narrow.VerticalScrollBarVisibility(C::ScrollBarVisibility::Disabled);
            narrow.HorizontalContentAlignment(X::HorizontalAlignment::Stretch);narrow.VerticalContentAlignment(X::VerticalAlignment::Stretch);
            narrow.Content(page);AllowNarrowViewport(narrow,page,popup_minimum::HistoryWidth);history_.Content(narrow);
        }
        OpenDesktopWindow(history_);
    }

    void RequestSpace(){geometry_.Start(wake_->Handle());}
    void AdvancePlacement(){
        LayoutSample observed;
        if(!geometry_.Take(observed)){
            if(!deferredPlacement_||menuOpen_||menuRequest_)return;
            if(!geometry_.Latest(observed)){geometry_.Retry();return;}
        }
        deferredPlacement_.reset();
        const bool sameShell=RefreshNative(observed);
        if(!sameShell||GetTickCount64()-observed.observed>250){
            // Incomplete refresh is not a reason to blank a still safe panel.
            // No new placement is applied from a stale taskbar or tree.
            if(attached_&&(!sameShell||!observed.trusted||!SafeHere(tray_.hwnd,observed)))Place(std::nullopt);
            geometry_.Retry();return;
        }
        if(menuOpen_||menuRequest_){
            if(attached_&&!SafeHere(tray_.hwnd,observed))Place(std::nullopt);
            deferredPlacement_=std::move(observed);return;
        }
        bool was=attached_;
        if(Place(observed.slot)&&!was)RenderFrame();
    }
    bool Place(std::optional<Placement> space){
        if(!space){
            if(menuOpen_||menuRequest_){StopMenuDismiss();menu_.Hide();}
            if(tray_.hwnd)ShowWindow(tray_.hwnd,SW_HIDE);
            attached_=false;
            return false;
        }
        if(!IsWindow(tray_.hwnd)){
            tray_.Close();
            auto host=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,Name,L"",WS_POPUP|WS_CLIPCHILDREN,
                0,0,space->pixels.cx,space->pixels.cy,nullptr,nullptr,exe_,this);
            if(!host)return false;
            tray_.Init(host);tray_.source.Content(panel_.Surface());
            try{if(SystemAnimations())PrepareMenuMotion(H::ElementCompositionPreview::GetElementVisual(panel_.Surface()).Compositor());}catch(...){}
        }
        attached_=AttachOwned(tray_.hwnd,*space);
        if(!attached_){ShowWindow(tray_.hwnd,SW_HIDE);return false;}
        tray_.Layout();
        return GetAncestor(tray_.hwnd,GA_PARENT)==space->shell && GetAncestor(tray_.core,GA_PARENT)==tray_.hwnd;
    }

    void RenderFrame(){if(!sampler_)return;tb::ThermalEvents anomaly;const auto v=sampler_->peek(&anomaly);if(!v.sequence)return;shown_=v;auto fmt=[](wchar_t const*s,const std::optional<double>&n){return std::wstring(s)+(n?std::to_wstring(int(std::round(*n))):L"—")+L" %";};
       auto up=tb::speed(v.traffic.valid?v.traffic.upRate:0),down=tb::speed(v.traffic.valid?v.traffic.downRate:0),cpu=fmt(L"CPU: ",v.cpu),ram=fmt(L"RAM: ",v.ram);wchar_t freq[40]{},t[64]{};
       if(v.ghz)swprintf(freq,40,L"  %.2f GHz",*v.ghz);else wcscpy(freq,L"  — GHz");
       const auto& view=v.temperatureView;
       if(view.celsius)swprintf(t,64,L"CPU: %.0f °C",*view.celsius);
       else {const wchar_t* why=L"—";
          if(view.state==tb::TempViewState::Unavailable)why=tb::temperatureStatus(tb::TempStatus::Unavailable);
          else if(view.state==tb::TempViewState::PermissionDenied)why=tb::temperatureStatus(tb::TempStatus::PermissionDenied);
          else if(view.state==tb::TempViewState::NotIntegrated)why=tb::temperatureStatus(tb::TempStatus::NotIntegrated);
          swprintf(t,64,L"%ls",why);}
       const bool warning=view.spreadWarning;panel_.Set({up,down,cpu,ram,warning?std::wstring_view(L"重涂硅脂"):std::wstring_view(t),freq},warning);if(thermalJournal_.Set(anomaly)){RefreshThermalRows();QueueWarmSettings();}
    }
 public:
    explicit Desktop(HINSTANCE instance):exe_(instance){state_.refresh=settingsData_.period;state_.app=settingsData_.target;state_.cpuFirstThread=settingsData_.hardwareMonitor;
       WNDCLASSW wc{};wc.hInstance=exe_;wc.lpszClassName=Name;wc.lpfnWndProc=Callback;wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(exe_,MAKEINTRESOURCEW(101));wc.style=CS_DBLCLKS;if(!RegisterClassW(&wc))winrt::throw_last_error();SetupMenu();}
    int Run(){sessionWindow_=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,Name,L"Daily-emo TaskBar Controller",WS_OVERLAPPED,0,0,0,0,nullptr,nullptr,exe_,this);if(!sessionWindow_)winrt::throw_last_error();sampler_=std::make_unique<tb::Sampler>(sessionWindow_,tb::exeDir(),state_.refresh,temperature_);sampler_->setHardwareMonitor(state_.cpuFirstThread);sampler_->start();QueueWarmSettings();RequestSpace();
        bool done=false;MSG m{};while(!done){ReleaseClosedDesktopWindows();AdvancePlacement();ProgressPreferences();if(menuRequest_&&GetTickCount64()-menuRequest_>900)menuRequest_=0;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){if(m.message==WM_QUIT){done=true;break;}TranslateMessage(&m);DispatchMessageW(&m);}if(!done){auto h=wake_->Handle();MsgWaitForMultipleObjectsEx(h?1:0,h?&h:nullptr,100,QS_ALLINPUT,MWMO_INPUTAVAILABLE);}}
       if(testRequested_){
           sampler_->stop();
           if(!temperature_.close()){
               MessageBoxW(sessionWindow_,L"原测温会话清理未完成，已取消试跑。",L"TaskBar",MB_ICONWARNING);
               return 8;
           }
           return tb::launch::TestAfterExit;
       }
       return 0;
    }
    ~Desktop(){StopMenuDismiss();StopSettingsMotion();geometry_.Stop();alive_.reset();if(sampler_)sampler_->stop();if(preferencesWorker_.valid())preferencesWorker_.wait();if(prefsStarted_!=prefsWanted_)settingsData_.save(state_.refresh,state_.app,state_.cpuFirstThread);for(auto& life:popupLife_)life.events.reset();StopHistoryTransition();if(settings_&&!popupLife_[0].closed)settings_.Close();if(history_&&!popupLife_[1].closed)history_.Close();tray_.Close();if(IsWindow(sessionWindow_))DestroyWindow(sessionWindow_);}
};
}
