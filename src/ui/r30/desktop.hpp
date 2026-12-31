#pragma once
#include "history_calendar.hpp"
#include "history_scale.hpp"
#include "popup_minimum.hpp"
#include "../login_entry.hpp"
#include "../startup_cleanup.hpp"
#include "../launch_mode.hpp"
#include <shobjidl.h>
#include <commctrl.h>
#include <dwmapi.h>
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
#include "settings_trend.hpp"
#include "readout.hpp"
#include "runtime_schedule.hpp"
#include "../../temperature/deferred_source.hpp"
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Windows.Storage.Streams.h>
#include "placement.hpp"
#include "style.hpp"
#include "ui_wake.hpp"
#include "../../update/controller.hpp"
#include "refresh_rates.hpp"
#include <limits>
#include <cstring>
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
#ifdef MINE_HISTORY_PREVIEW
public:
    static constexpr bool qa_=true;
#else
    static constexpr bool qa_=false;
#endif
    HINSTANCE exe_;
    bool testRequested_{},sessionEnding_{},endingConfirmed_{};
    bool monitoringStopped_{},monitoringSaved_{true};
    tb::Snapshot shown_{};
    Module panel_;
#ifdef MINE_HISTORY_PREVIEW
    tb::Settings settingsData_{L""};
    struct PreviewTemperature final : tb::TemperatureSource {
        tb::Temperature read(uint64_t seq) noexcept override {return tb::PendingTemperature{}.read(seq);}
        bool close() noexcept {return true;}
    } temperature_;
#else
    tb::Settings settingsData_;
    tb::DeferredTemperature<tb::HawkTemperature> temperature_{tb::exeDir()};
#endif
    std::unique_ptr<tb::Sampler> sampler_;
    ViewState state_;
    ViewJournal thermalJournal_;
    bool writingThermals_{};
    std::future<bool> preferencesWorker_;uint64_t prefsWanted_{},prefsStarted_{},prefsSaved_{},prefsFailed_{};
    C::StackPanel settingsPage_{nullptr};
    C::Expander settingsAbout_{nullptr},thermalExpander_{nullptr};
    bool thermalClosing_{};
    double thermalHeaderHeight_{50};
    C::ScrollViewer settingsScroll_{nullptr};
    double settingsHeaderHeight_{48};
    C::TextBlock settingsAboutLabel_{nullptr};
    std::vector<X::FrameworkElement> settingsInputs_;
    UI::Dispatching::DispatcherQueueTimer settingsResizeTimer_{nullptr};
    Clock::time_point settingsResizeStart_{};
    int settingsStartHeight_{},settingsGoalHeight_{},settingsStartY_{},settingsGoalY_{};
    bool settingsPreparing_{},settingsAboutClosing_{};
    SettingsGeometryOwner settingsGeometry_;
    bool settingsNativeTracking_{};
    struct WarmGeometry { HMONITOR monitor{}; RECT work{},bounds{}; UINT dpi{}; int wChrome{},hChrome{}; bool commonScale{}; } warmGeometry_;
    struct PreparedEvent {thermal_events::Event input{};std::array<std::wstring,4> text;};
    std::array<PreparedEvent,thermal_events::Capacity> preparedEvents_{};
    bool warmQueued_{};
    static constexpr X::CornerRadius SettingsCorners{8,8,8,8};
    C::Grid thermalTable_{nullptr};
    C::TextBlock thermalStatus_{nullptr},thermalEmpty_{nullptr};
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
    C::TextBlock appCaption_{nullptr};
    C::TextBlock settingNote_{nullptr};
    C::ListView historyList_{nullptr};
    C::TextBlock historySummary_{nullptr};
    struct HistoryRow {
        std::array<std::wstring,4> text;
        Bytes total{};
        bool empty{};
        unsigned band{};
    };
    history_scale::Scale historyScale_;
    static constexpr int defaultScale_=int(history_scale::Mode::Balanced);
    std::vector<HistoryRow> historyRows_;
    int displayedHistoryPeriod_=-1,displayedHistoryScale_=-1;
    unsigned historyContainers_{};
    int period_=0,sizeMode_=defaultScale_,errors_=0;
    bool verifiedSettingsMaterial_{},verifiedHistoryMaterial_{},historyCalendar_{};
    bool attached_=false,menuOpen_=false;ULONGLONG menuRequest_=0;
    std::shared_ptr<UiWake> wake_=std::make_shared<UiWake>();
    tb::update::Controller updater_{wake_};
    PositionTracker geometry_; std::optional<LayoutSample> deferredPlacement_;
    std::shared_ptr<int> alive_=std::make_shared<int>(0);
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
    LRESULT Dispatch(HWND hwnd,UINT msg,WPARAM a,LPARAM b){
        if(hwnd==sessionWindow_&&msg==WM_CLOSE){PostQuitMessage(0);return 0;}
        // Sampler already coalesces notifications. Consume the latest frame
        // here so a nested Win32 loop (for example, the app picker) also paints.
        if(hwnd==sessionWindow_&&msg==WM_APP+1){
            if(!sessionEnding_)RenderFrame();
            else if(sampler_)sampler_->peek(); // rearm notifications if logoff is cancelled
            return 0;
        }
        if(hwnd==sessionWindow_&&msg==WM_POWERBROADCAST&&a==PBT_APMRESUMEAUTOMATIC&&sampler_){readout_={};readout_.started=readout_.latest=tb::sampling::nowMs();shown_={};PresentReadings();sampler_->resume();return TRUE;}
        if(hwnd==sessionWindow_&&(msg==WM_DISPLAYCHANGE||msg==WM_SETTINGCHANGE||msg==WM_TIMECHANGE)){
            warmGeometry_={};PrepareEventText(true);QueueWarmSettings();QueueSettingsFit();
        }
        if(hwnd==sessionWindow_&&msg==WM_QUERYENDSESSION){
            // Never delete, verify or launch an update during Windows shutdown.
            sessionEnding_=true;
            if(sampler_)sampler_->requestCheckpoint();
#ifndef MINE_HISTORY_PREVIEW
            updater_.sessionQuery();
#endif
            return TRUE;
        }
        if(hwnd==sessionWindow_&&msg==WM_ENDSESSION){
            sessionEnding_=bool(a);
#ifndef MINE_HISTORY_PREVIEW
            updater_.sessionEnd(sessionEnding_);
#endif
            if(sessionEnding_){
                endingConfirmed_=true;
                if(sampler_)sampler_->requestStop();
                PostQuitMessage(0);
            }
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
            row.Click(callback);menu_.Items().Append(row);return row;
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
                ReleaseHistoryView();
                history_=nullptr;
            }else{
                ReleaseStartupView();overview_.reset();appCaption_=nullptr;chooseApp_=nullptr;chooseAppRow_=nullptr;settingNote_=nullptr;thermalCells_.clear();thermalStatus_=nullptr;thermalEmpty_=nullptr;
                ResetUpdateUI();StopSettingsMotion();settingsGeometry_.Reset();settingsNativeTracking_=false;settingsInputs_.clear();settingsAbout_=nullptr;settingsScroll_=nullptr;settingsAboutLabel_=nullptr;settingsHeaderHeight_=48;settingsAboutClosing_=false;
                thermalTable_=nullptr;thermalExpander_=nullptr;thermalClosing_=false;thermalHeaderHeight_=50;
                settingsPage_=nullptr;settingsFitQueued_=false;settingsPreparing_=false;settings_=nullptr;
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
    void SetPopupContent(X::Window const& window,X::FrameworkElement const& root,std::weak_ptr<int> guard){
        window.Content(root);
        // WinUI themes the client area. Keep the native DWM caption in sync too.
        auto apply=[hwnd=HostWindow(window),guard](X::FrameworkElement const& content){
            if(!guard.lock())return;
            const BOOL dark=content.ActualTheme()==X::ElementTheme::Dark;
            // An unsupported attribute leaves the system's default caption intact.
            DwmSetWindowAttribute(hwnd,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof dark);
        };
        root.ActualThemeChanged([apply](X::FrameworkElement const& sender,auto&&){apply(sender);});
        apply(root);
    }
    void OpenDesktopWindow(X::Window const& window){
        // Let Windows display this ordinary top-level window directly.
        // QA leaves focus with the user's current window; production activates normally.
        if(qa_)window.AppWindow().Show(false);
        else window.Activate();
    }

    void ChangeRate(int next){if(!tb::validPeriod(next)||next==state_.refresh)return;state_.refresh=next;sampler_->setPeriod(next);BeginPreferences();}
    void ChangeCpuSource(bool b){if(state_.cpuFirstThread==b)return;state_.cpuFirstThread=b;readout_.cpu={};readout_.switching=tb::sampling::nowMs();sampler_->setHardwareMonitor(b);PresentReadings();BeginPreferences();}
    static void Note(C::TextBlock const& note,std::wstring_view message){
        if(!note)return;
        note.Text(hstring{message});
        note.Visibility(message.empty()?X::Visibility::Collapsed:X::Visibility::Visible);
    }
    void BeginPreferences(){++prefsWanted_;Note(settingNote_,L"");ProgressPreferences();}
    void CollectPreferences(){
        bool ok=false;
        try{ok=preferencesWorker_.get();}catch(...){}
        if(writingThermals_){
            writingThermals_=false;
            if(ok)thermalJournal_.saved=thermalJournal_.started;
            const bool failed=!ok;
            if(thermalJournal_.writeError!=failed){
                thermalJournal_.writeError=failed;
                if(thermalTable_&&!popupLife_[0].closed)RefreshThermalRows();
            }
            return;
        }
        if(ok)prefsSaved_=prefsStarted_;
        else{prefsFailed_=prefsStarted_;Note(settingNote_,L"配置未保存");}
    }
    void ProgressPreferences(){
        if(preferencesWorker_.valid()&&preferencesWorker_.wait_for(std::chrono::milliseconds(0))==std::future_status::ready)
            CollectPreferences();
        if(preferencesWorker_.valid())return;
        // Prefer explicit edits. Keep at most one INI write in flight, and
        // capture the latest event peaks when the previous write finishes.
        if(prefsStarted_==prefsWanted_){
            if(thermalJournal_.changed==thermalJournal_.started||thermalJournal_.readError||qa_)return;
            thermalJournal_.started=thermalJournal_.changed;
            writingThermals_=true;
            preferencesWorker_=DispatchBackground(wake_,[cfg=settingsData_,rows=thermalJournal_.merged]{
                return cfg.saveThermal(rows);
            });
            return;
        }
        prefsStarted_=prefsWanted_;
        preferencesWorker_=DispatchBackground(wake_,[cfg=settingsData_,r=state_.refresh,a=state_.app,b=state_.cpuFirstThread]()mutable{
            return cfg.save(r,a,b);
        });
    }
    bool FinishPreferences() noexcept{
        try{
            if(preferencesWorker_.valid())CollectPreferences();
            if(prefsSaved_==prefsWanted_)return true;
            prefsStarted_=prefsWanted_;
            if(!settingsData_.save(state_.refresh,state_.app,state_.cpuFirstThread))return false;
            prefsSaved_=prefsWanted_;return true;
        }catch(...){return false;}
    }
    void FitAppCaption(){
        if(!appCaption_)return;
        const auto path=ResolvedApplication(state_.app);
        const auto sep=path.find_last_of(L"\\/");
        const auto file=path.substr(sep==path.npos?0:sep+1);
        auto text=file.empty()?std::wstring(L"选择应用"):file;
        // Measure against the row slot, never the current (possibly shortened) caption.
        // The right-aligned Button takes its own native desired width within that slot.
        const auto picker=chooseApp_.Content().as<C::Grid>();
        const auto pad=chooseApp_.Padding(),edge=chooseApp_.BorderThickness();
        const auto chrome=pad.Left+pad.Right+edge.Left+edge.Right+picker.ColumnSpacing()
                         +picker.ColumnDefinitions().GetAt(1).Width().Value;
        const auto width=chooseAppRow_.ColumnDefinitions().GetAt(2).ActualWidth()-chrome-3;
        if(width>1&&!file.empty()&&!tb::memory_action::builtin(state_.app)){
            auto probe=fluent::Label(L"");
            probe.FontFamily(appCaption_.FontFamily());probe.FontSize(appCaption_.FontSize());
            probe.FontWeight(appCaption_.FontWeight());
            auto fits=[&](const std::wstring& value){
                probe.Text(hstring{value});probe.Measure({INFINITY,INFINITY});
                return probe.DesiredSize().Width<=width;
            };
            if(!fits(file)){
                // Preserve both the start and distinguishing suffix, including the extension.
                auto dot=file.find_last_of(L'.');
                const size_t suffix=dot==file.npos?0:file.size()-dot;
                auto clipped=[&](size_t keep){
                    size_t tail=(std::min)(keep,(std::max)(suffix+3,(keep+1)/2));
                    size_t left=keep-tail,right=file.size()-tail;
                    if(left&&IS_HIGH_SURROGATE(file[left-1]))--left;
                    if(right<file.size()&&IS_LOW_SURROGATE(file[right]))++right;
                    return file.substr(0,left)+L"…"+file.substr(right);
                };
                size_t lo=0,hi=file.size()-1;
                while(lo<hi){
                    const auto mid=(lo+hi+1)/2;
                    if(fits(clipped(mid)))lo=mid;else hi=mid-1;
                }
                text=clipped(lo);
            }
        }
        if(appCaption_.Text()!=text)appCaption_.Text(hstring{text});
    }
    void UpdateAppChoice(){
        if(!chooseApp_)return;
        const auto effective=ResolvedApplication(state_.app);
        SetName(chooseApp_,effective.empty()?std::wstring{L"选择双击打开的软件"}:L"更改双击打开的软件："+effective);
        const auto hint=tb::memory_action::builtin(state_.app)?std::wstring(L"选择程序或快捷方式"):effective+L"\n右键可恢复内置内存清理";
        auto tip=fluent::Label(hint);
        tip.MaxWidth(420);tip.TextWrapping(X::TextWrapping::Wrap);
        C::ToolTipService::SetToolTip(chooseApp_,tip);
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


#include "settings_visuals.inc"
#include "settings_overview.inc"
#include "update_host.inc"
#include "settings_details.inc"
#include "settings_startup.inc"

    void Settings(){
        if(popupLife_[0].closed){popupLife_[0].reopenRequested=true;return;}
        if(!settings_){
            settingsPreparing_=true;
            settings_=Popup(L"设置",InitialWidth,InitialHeight,false);
            C::StackPanel page;page.Padding({20,16,20,18});
            page.Resources(SettingsResources());settingsPage_=page;
            AddOverview(page);
            auto items=SettingsCard(L"SettingsCard");
            std::weak_ptr<int> guard=popupLife_[0].events;
            auto note=AddStartupSetting(items);
            chooseApp_=C::Button();chooseApp_.HorizontalContentAlignment(X::HorizontalAlignment::Stretch);
            C::Grid picker;picker.ColumnSpacing(8);fluent::Column(picker,1,X::GridUnitType::Star);fluent::Column(picker,16);
            appCaption_=DetailText(L"");appCaption_.TextWrapping(X::TextWrapping::NoWrap);
            appCaption_.HorizontalAlignment(X::HorizontalAlignment::Stretch);
            appCaption_.VerticalAlignment(X::VerticalAlignment::Center);fluent::Put(picker,appCaption_,0,0);
            auto browse=SettingsIcon(SettingGlyph::Folder);browse.Width(14);browse.Height(14);
            fluent::Put(picker,browse,1,0);chooseApp_.Content(picker);
            picker.SizeChanged([this,guard](auto&&,auto&&){if(guard.lock())FitAppCaption();});
            chooseApp_.Click([this,guard](auto&&,auto&&){if(guard.lock())SelectApp();});
            AddSetting(items,SettingGlyph::Launch,L"双击操作",chooseApp_,false,true);
            auto slots=chooseAppRow_.ColumnDefinitions();
            slots.GetAt(1).Width({68,X::GridUnitType::Pixel});
            slots.GetAt(2).MaxWidth(std::numeric_limits<double>::infinity());
            chooseApp_.MinWidth(SettingsChoiceWidth);
            chooseApp_.HorizontalAlignment(X::HorizontalAlignment::Right);
            chooseAppRow_.SizeChanged([this,guard](auto&&,auto&&){if(guard.lock())FitAppCaption();});
            UpdateAppChoice();
            C::ComboBox rate;
            SetName(rate,L"刷新间隔");
            for(const auto& choice:refresh_rate::Choices)rate.Items().Append(box_value(hstring{choice.label}));
            for(size_t i=0;i<refresh_rate::Choices.size();++i)
                if(refresh_rate::Choices[i].ms==unsigned(state_.refresh))rate.SelectedIndex(int(i));
            rate.SelectionChanged([this,guard](auto const& sender,auto&&){
                auto index=sender.template as<C::ComboBox>().SelectedIndex();
                if(!guard.lock()||index<0||size_t(index)>=refresh_rate::Choices.size())return;
                const auto next=int(refresh_rate::Choices[size_t(index)].ms);
                if(next!=state_.refresh)ChangeRate(next);
            });
            AddSetting(items,SettingGlyph::Refresh,L"刷新间隔",rate);
            C::ComboBox loadSource;
            SetName(loadSource,L"CPU 使用率来源");
            for(auto label:{L"系统总量",L"硬件监控"})loadSource.Items().Append(box_value(label));
            loadSource.SelectedIndex(state_.cpuFirstThread?1:0);
            loadSource.SelectionChanged([this,guard](auto const& sender,auto&&){
                const auto index=sender.template as<C::ComboBox>().SelectedIndex();
                if(guard.lock()&&index>=0&&index<=1&&(index==1)!=state_.cpuFirstThread)ChangeCpuSource(index==1);
            });
            AddSetting(items,SettingGlyph::Pulse,L"CPU 使用率来源",loadSource);
            settingNote_=fluent::Label(L"",L"CaptionTextBlockStyle");settingNote_.TextWrapping(X::TextWrapping::Wrap);
            settingNote_.RegisterPropertyChangedCallback(X::UIElement::VisibilityProperty(),
                [this,guard](auto&&,auto&&){if(guard.lock())SettingsContentChanged();});
            Note(settingNote_,prefsFailed_&&prefsFailed_==prefsWanted_?L"保存失败，请检查程序目录的写入权限。":L"");
            settingNote_.Margin({2,8,2,0});page.Children().Append(settingNote_);
            AddSettingsDetails(page,items);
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
                    thermalExpander_.ClearValue(X::FrameworkElement::MaxHeightProperty());
                    settingsPreparing_=false;QueueSettingsFit();
                });
            });
            scroll.SizeChanged([this,guard](auto&&,auto&&){if(guard.lock())QueueSettingsFit();});
            scroll.HorizontalScrollBarVisibility(C::ScrollBarVisibility::Disabled);
            C::Grid viewport;viewport.Children().Append(page);
            scroll.Content(viewport);AllowNarrowViewport(scroll,viewport,popup_minimum::SettingsWidth);
            SetPopupContent(settings_,scroll,guard);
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
        if(IsIconic(HostWindow(settings_)))ShowWindow(HostWindow(settings_),SW_RESTORE);
        else OpenDesktopWindow(settings_);
    }

#include "history_view.inc"

    void RequestSpace(){geometry_.Start(wake_->Handle());}
    void AdvancePlacement(){
        LayoutSample observed;
        if(!geometry_.Take(observed)){
            if(!deferredPlacement_||menuOpen_||menuRequest_)return;
            if(!geometry_.Latest(observed)){geometry_.Retry();return;}
        }
        deferredPlacement_.reset();
        // The tracker owns retry timing. A missing taskbar is a state, not
        // a request to force another scan of the same missing HWND.
        if(!observed.geometry){if(attached_)Place(std::nullopt);return;}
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
        const bool was=attached_;
        const bool placed=Place(observed.slot);
        if(!placed&&observed.slot)geometry_.Retry();
        if(placed&&!was)PresentReadings();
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
        if(GetAncestor(tray_.hwnd,GA_PARENT)==space->shell&&GetAncestor(tray_.core,GA_PARENT)==tray_.hwnd)return true;
        ShowWindow(tray_.hwnd,SW_HIDE);attached_=false;
        return false;
    }

    Readout readout_;
    void PresentReadings(){
        if(overview_)DrawOverview();
        if(!attached_)return;
        const auto& v=shown_;
        const bool network=v.traffic.valid&&!readout_.expired;
        auto up=network?tb::speed(v.traffic.upRate):std::wstring(L"0.00 KB/s");
        auto down=network?tb::speed(v.traffic.downRate):up;
        auto cpu=L"CPU: "+readout_.cpu.format(false,true);
        auto ram=L"RAM: "+readout_.ram.format(false,true);
        auto freq=readout_.ghz.format(true);
        auto temp=readout_.temperature(v.temperatureView,true);
        panel_.Set({up,down,cpu,ram,temp,freq},readout_.temperatureHot(v.temperatureView));
    }
    void RenderFrame(){
        if(!sampler_)return;
        tb::ThermalEvents anomaly;
        bool hardware{};
        auto v=sampler_->peek(&anomaly,&hardware);
        if(!v.sequence||v.sequence<=shown_.sequence||v.at<readout_.started)return;
        if(hardware!=state_.cpuFirstThread||v.at<readout_.switching)v.cpu.reset();
        shown_=v;readout_.observe(v,tb::sampling::nowMs());
        if(!readout_.expired)overviewHistory_.Observe(v);
        PresentReadings();
        if(thermalJournal_.Set(anomaly,settingsData_)&&thermalTable_&&!popupLife_[0].closed)
            RefreshThermalRows();
    }
 public:
#ifdef MINE_HISTORY_PREVIEW
    explicit Desktop(HINSTANCE instance):exe_(instance){
#else
    Desktop(HINSTANCE instance,tb::Settings prefs)
        :exe_(instance),settingsData_(std::move(prefs)){
#endif
        thermalJournal_.Load(settingsData_);
        state_.refresh=settingsData_.period;
        state_.app=settingsData_.target;
        state_.cpuFirstThread=settingsData_.hardwareMonitor;
        WNDCLASSW wc{};
        wc.hInstance=exe_;wc.lpszClassName=Name;wc.lpfnWndProc=Callback;
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(exe_,MAKEINTRESOURCEW(101));
        wc.style=CS_DBLCLKS;
        if(!RegisterClassW(&wc))winrt::throw_last_error();
        SetupMenu();
    }
private:
    void StartMonitoring(){
        sessionWindow_=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,Name,L"Daily-emo TaskBar Controller",
            WS_OVERLAPPED,0,0,0,0,nullptr,nullptr,exe_,this);
        if(!sessionWindow_)winrt::throw_last_error();
        sampler_=std::make_unique<tb::Sampler>(sessionWindow_,tb::exeDir(),state_.refresh,temperature_);
        sampler_->setHardwareMonitor(state_.cpuFirstThread);
        readout_.latest=readout_.started=tb::sampling::nowMs();
        sampler_->start();
        QueueWarmSettings();
        RequestSpace();
    }
    void ServiceTurn(){
        // Input and the latest sample are dispatched before auxiliary work.
        // A sustained message backlog cannot starve completed worker results.
        ReleaseClosedDesktopWindows();
        if(readout_.age(tb::sampling::nowMs()))PresentReadings();
        if(menuRequest_&&GetTickCount64()-menuRequest_>=900)menuRequest_=0;
        AdvancePlacement();
        if(sessionEnding_)return;
        ProgressPreferences();
        ProgressStartup();
        ProgressHistory();
        ProgressUpdate();
    }
    DWORD NextWait()const{
        runtime::WaitPlan plan;
        const auto now=GetTickCount64();
        plan.until(tb::sampling::nowMs(),readout_.nextTransition());
        if(menuRequest_)plan.until(now,menuRequest_+900);
        if(!sessionEnding_)plan.until(now,updater_.nextWake(now));
        // Destruction can complete just after the XAML Closed callback.
        for(auto const& life:popupLife_)if(life.closed)plan.within(32);
        if(!wake_->Handle())plan.within(100); // no event available: degraded fallback only
        return plan.timeout();
    }
    void PumpMessages(){
        MSG msg{};
        for(;;){
            runtime::Batch batch{runtime::Batch::Clock::now()};
            while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
                if(msg.message==WM_QUIT||endingConfirmed_)return;
                TranslateMessage(&msg);DispatchMessageW(&msg);
                if(endingConfirmed_||batch.yieldAfter(runtime::Batch::Clock::now()))break;
            }
            if(endingConfirmed_)return;
            ServiceTurn();
            auto signal=wake_->Handle();
            const auto result=MsgWaitForMultipleObjectsEx(signal?1:0,signal?&signal:nullptr,
                                                           NextWait(),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if(result==WAIT_FAILED)winrt::throw_last_error();
        }
    }
    bool StopMonitoring()noexcept{
        if(monitoringStopped_)return monitoringSaved_;
        monitoringStopped_=true;
        if(sampler_)sampler_->requestStop();
        const bool prefs=FinishPreferences();
        const bool traffic=!sampler_||sampler_->stop();
        // Account for a last sample posted just before quit. No traffic file
        // participates in this save, and a bad log cannot block normal exit.
        if(sampler_&&!thermalJournal_.readError){
            try{
                thermalJournal_.Set(sampler_->anomalies(),settingsData_);
                if(thermalJournal_.changed!=thermalJournal_.saved&&!settingsData_.saveThermal(thermalJournal_.merged))
                    OutputDebugStringW(L"TaskbarMonitor: temperature history could not be saved");
            }catch(...){OutputDebugStringW(L"TaskbarMonitor: temperature history unavailable");}
        }
        const bool driver=temperature_.close();
        if(startupWriting_&&startupWork_.valid()&&!endingConfirmed_)startupWork_.wait();
        return monitoringSaved_=prefs&&traffic&&driver;
    }
public:
    int Run(void (*ready)(void*)=nullptr,void* context=nullptr){
        StartMonitoring();
        if(ready)ready(context);
        PumpMessages();
#ifndef MINE_HISTORY_PREVIEW
       if(updater_.committed()&&!sessionEnding_&&!testRequested_)return CommitUpdateExit();
#endif
       const bool stopped=StopMonitoring();
       if(testRequested_){
           if(!stopped){
               MessageBoxW(sessionWindow_,L"原测温会话清理未完成，已取消试跑。",L"TaskBar",MB_ICONWARNING);
               return 8;
           }
           return tb::launch::TestAfterExit;
       }
       return 0;
    }
    ~Desktop(){
        StopMenuDismiss();StopSettingsMotion();ResetUpdateUI();geometry_.Stop();alive_.reset();
        StopMonitoring();
        for(auto& life:popupLife_)life.events.reset();
        StopHistoryTransition();
        if(settings_&&!popupLife_[0].closed)settings_.Close();
        if(history_&&!popupLife_[1].closed)history_.Close();
        tray_.Close();
        if(IsWindow(sessionWindow_))DestroyWindow(sessionWindow_);
    }
};
}
