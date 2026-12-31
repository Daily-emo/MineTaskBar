#ifndef MINE_HISTORY_PREVIEW
#error This WinUI preview requires the isolated Desktop build.
#endif
#include <winsock2.h>
#include <windows.h>
#include <intrin.h>
#include <chrono>
#include <vector>
#include "ui/platform.hpp"
#include "sampling/sampler.hpp"
#include "ui/launch_mode.hpp"
#include "ui/r30/desktop.hpp"

namespace {
using namespace taskbar;
FILE* logFile{};
int failures{};

void expect(bool ok,const char* what){
    fprintf(logFile,"%s %s\n",ok?"PASS":"FAIL",what);
    fflush(logFile);
    if(!ok)++failures;
}

Desktop* previewHost{};
void pump(int delay=300){
    auto until=GetTickCount64()+delay;
    MSG msg{};
    do{
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if(previewHost)previewHost->ProgressHistory();
        Sleep(5);
    }while(GetTickCount64()<until);
}

// Capture only the preview's own top-level window. Crop the invisible resize frame.
void shot(HWND hwnd,const char* name,unsigned delay=450){
    if(delay)pump(delay);
    DWORD pid{};
    RECT rect{};
    if(!hwnd||!GetWindowThreadProcessId(hwnd,&pid)||pid!=GetCurrentProcessId()||
       !GetWindowRect(hwnd,&rect)||IsRectEmpty(&rect)){
        expect(false,"valid preview window");
        return;
    }
    int w=rect.right-rect.left,h=rect.bottom-rect.top;
    HDC src=GetDC(hwnd),dc=src?CreateCompatibleDC(src):nullptr;
    BITMAPINFO bi{};
    auto& info=bi.bmiHeader;
    info.biSize=sizeof info;info.biWidth=w;info.biHeight=-h;info.biPlanes=1;info.biBitCount=32;
    void* data=nullptr;
    HBITMAP bmp=dc?CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&data,nullptr,0):nullptr;
    auto old=bmp?SelectObject(dc,bmp):nullptr;
    bool ok=old&&old!=HGDI_ERROR&&data&&PrintWindow(hwnd,dc,2);
    GdiFlush();
    if(ok){
        auto attr=reinterpret_cast<HRESULT(WINAPI*)(HWND,DWORD,void*,DWORD)>(
            GetProcAddress(GetModuleHandleW(L"dwmapi.dll"),"DwmGetWindowAttribute"));
        RECT visible=rect,frame{};
        if(attr&&SUCCEEDED(attr(hwnd,9,&frame,sizeof frame))&&!IsRectEmpty(&frame)&&
           frame.left>=rect.left&&frame.right<=rect.right&&frame.top>=rect.top&&frame.bottom<=rect.bottom)
            visible=frame;
        info.biWidth=visible.right-visible.left;
        info.biHeight=visible.top-visible.bottom;
        BITMAPFILEHEADER file{};
        file.bfType=0x4d42;file.bfOffBits=sizeof file+sizeof info;
        file.bfSize=file.bfOffBits-4*info.biWidth*info.biHeight;
        FILE* out=fopen(name,"wb");
        ok=out!=nullptr;
        if(out){
            ok=fwrite(&file,sizeof file,1,out)==1&&fwrite(&info,sizeof info,1,out)==1;
            for(int y=visible.top;ok&&y<visible.bottom;++y){
                auto pixels=static_cast<DWORD*>(data)+(y-rect.top)*w+visible.left-rect.left;
                ok=fwrite(pixels,4,info.biWidth,out)==size_t(info.biWidth);
            }
            if(fclose(out))ok=false;
        }
    }
    if(old&&old!=HGDI_ERROR)SelectObject(dc,old);
    if(bmp)DeleteObject(bmp);
    if(dc)DeleteDC(dc);
    if(src)ReleaseDC(hwnd,src);
    fprintf(logFile,"window=%dx%d dpi=%u\n",w,h,GetDpiForWindow(hwnd));
    expect(ok,name);
}

void checkCaption(HWND hwnd,C::ScrollViewer const& scroll){
    BOOL nativeDark=FALSE;
    HRESULT hr=E_PENDING;
    const auto start=GetTickCount64();
    // Loaded and ActualThemeChanged may arrive on a later compositor frame.
    // Wait for the actual frame state without writing a DWM attribute here.
    bool matched=false;
    do{
        pump(50);
        hr=DwmGetWindowAttribute(hwnd,DWMWA_USE_IMMERSIVE_DARK_MODE,&nativeDark,sizeof nativeDark);
        matched=scroll.IsLoaded()&&SUCCEEDED(hr)&&bool(nativeDark)==(scroll.ActualTheme()==X::ElementTheme::Dark);
    }while(!matched&&GetTickCount64()-start<2500);
    fprintf(logFile,"caption: loaded=%d rootDark=%d nativeDark=%d hr=%08x wait=%llums\n",
            int(scroll.IsLoaded()),int(scroll.ActualTheme()==X::ElementTheme::Dark),int(nativeDark),
            unsigned(hr),(unsigned long long)(GetTickCount64()-start));
    expect(matched,"native caption follows WinUI theme");
    DwmFlush();
}

void theme(HWND hwnd,C::ScrollViewer const& scroll,bool dark){
    // Change only the WinUI theme. The production window owns the native frame.
    auto desired=dark?X::ElementTheme::Dark:X::ElementTheme::Light;
    scroll.RequestedTheme(desired);
    pump();
    expect(scroll.ActualTheme()==desired,"requested theme applied");
    checkCaption(hwnd,scroll);
}

void checkSummary(Desktop& d,size_t count,Bytes total){
    auto expected=L"共 "+std::to_wstring(count)+L" 条记录　·　合计 "+Amount(total);
    expect(d.historySummary_.Visibility()==X::Visibility::Visible&&
           d.historySummary_.Text()==winrt::hstring{expected},"summary count and total");
}

void inspect(Desktop& d,bool longList=false){
    // A background window can skip compositor frames. Complete pending XAML
    // measure/arrange before comparing ActualWidth with the bound star sizes.
    d.historyList_.UpdateLayout();
    size_t measured=0;
    bool textOK=true,chartOK=true,sawTiny=false,sawZero=false;
    for(size_t i=0;i<d.historyRows_.size();++i){
        auto const& row=d.historyRows_[i];
        const auto fraction=d.HistoryFraction(row);
        chartOK&=std::isfinite(fraction)&&fraction>=0&&fraction<=1;
        auto container=d.historyList_.ContainerFromIndex(int(i));
        if(!container)continue; // Off-screen rows may not have been realized.
        auto root=container.as<C::ListViewItem>().ContentTemplateRoot().try_as<C::Grid>();
        if(!root||root.ActualWidth()<=0)continue;
        ++measured;
        auto children=root.Children();
        for(uint32_t j=0;j<4;++j){
            auto cell=children.GetAt(j).as<C::TextBlock>();
            textOK&=cell.Text()==winrt::hstring{row.text[j]}&&!cell.IsTextTrimmed();
        }
        auto chart=children.GetAt(4).as<C::Grid>();
        auto fill=chart.Children().GetAt(0).as<C::Border>();
        double track=chart.ActualWidth();
        double width=chart.Visibility()==X::Visibility::Collapsed||fill.Visibility()==X::Visibility::Collapsed
            ?0:fill.ActualWidth();
        double minimum=fraction>0&&d.displayedHistoryScale_==2?2.:0.;
        auto column=chart.ColumnDefinitions().GetAt(0);
        bool geometry=column.MinWidth()==minimum&&std::abs(column.Width().Value-fraction)<1e-6&&
                      std::abs(width-(std::max)(minimum,fraction*track))<=1.6;
        if(!geometry)fprintf(logFile,"mismatch row=%zu min=%.2f bound=%.8f desired=%.8f actual=%.2f\n",
                             i,column.MinWidth(),column.Width().Value,fraction,width);
        chartOK&=geometry;
        if(row.empty){
            chartOK&=chart.Visibility()==X::Visibility::Collapsed;
        }else{
            chartOK&=track>0&&chart.Visibility()==X::Visibility::Visible&&bool(chart.Background());
            if(row.total==0){
                sawZero=true;
                chartOK&=fraction==0&&fill.Visibility()==X::Visibility::Collapsed;
            }else{
                chartOK&=fraction>0&&fill.Visibility()==X::Visibility::Visible;
                if(row.total==1&&minimum>0){
                    sawTiny=true;
                    chartOK&=width>=1.5&&fraction*track<minimum;
                }
            }
        }
        fprintf(logFile,"row=%zu total=%s fraction=%.7f track=%.2f fill=%.2f\n",
                i,winrt::to_string(winrt::hstring{row.text[3]}).c_str(),fraction,track,width);
    }
    expect(measured>0,"realized rows");
    expect(textOK,"visible text matches projection without trimming");
    expect(chartOK,"bar widths match normalized totals within layout rounding");
    if(longList){
        expect(sawZero,"zero row keeps just the track");
        if(d.displayedHistoryScale_==2)expect(sawTiny,"one byte uses balanced minimum width");
    }
}

void longHistory(Desktop& d,C::ComboBox const& mode){
    constexpr int count=360;
    constexpr Bytes totals[]{0,1,10ull<<20,300ull<<20,1ull<<30,10ull<<30};
    const int today=Today();
    const auto latest=std::chrono::sys_days{history_calendar::Start(today/100)}+std::chrono::days{today%100-1};
    d.state_.traffic.clear();
    Bytes total=0;
    for(int i=0;i<count;++i){
        const std::chrono::year_month_day date{latest-std::chrono::days{i}};
        int key=int(date.year())*10000+unsigned(date.month())*100+unsigned(date.day());
        Bytes n=totals[i%6],up=n*(i%7+1)/10;
        d.state_.traffic.emplace(key,Traffic{up,n-up,0});
        total+=n;
    }
    d.displayedHistoryPeriod_=d.displayedHistoryScale_=-1;
    d.RequestHistory();
    pump(450);
    checkSummary(d,count,total);
    auto list=d.historyList_;
    auto source=list.ItemsSource();
    expect(list.Items().Size()==count,"360 consecutive daily rows");
    auto panel=list.ItemsPanelRoot().as<C::ItemsStackPanel>();
    C::ScrollViewer viewer{nullptr};
    for(X::DependencyObject node=panel;node&&node!=list;node=X::Media::VisualTreeHelper::GetParent(node)){
        viewer=node.try_as<C::ScrollViewer>();
        if(viewer)break;
    }
    if(!viewer){expect(false,"list scroll viewer");return;}
    auto moveTo=[&](int target){
        list.ScrollIntoView(list.Items().GetAt(target),C::ScrollIntoViewAlignment::Leading);
        const auto deadline=GetTickCount64()+2500;
        do{
            pump(75);
            list.UpdateLayout();
            if(panel.FirstVisibleIndex()<=target&&panel.LastVisibleIndex()>=target)break;
        }while(GetTickCount64()<deadline);
        pump(200);
        fprintf(logFile,"scroll target=%d first=%d offset=%.2f\n",target,panel.FirstVisibleIndex(),viewer.VerticalOffset());
        expect(panel.FirstVisibleIndex()<=target&&panel.LastVisibleIndex()>=target&&viewer.VerticalOffset()>0,
               "scrolled target is visible");
        inspect(d,true);
    };
    moveTo(count/2);
    const int first=panel.FirstVisibleIndex();
    const double offset=viewer.VerticalOffset();
    for(int i:{0,1,2}){
        mode.IsDropDownOpen(true);
        expect(mode.IsDropDownOpen(),"open real scale dropdown");
        pump(150);
        mode.SelectedIndex(i);
        pump(100);
        if(mode.IsDropDownOpen())mode.IsDropDownOpen(false);
        pump(450);
        expect(d.displayedHistoryScale_==i&&mode.SelectedIndex()==i&&!mode.IsDropDownOpen(),"scale applied when dropdown closed");
        expect(list.ItemsSource()==source,"scale retains list source");
        expect(panel.FirstVisibleIndex()==first&&std::abs(viewer.VerticalOffset()-offset)<1.,
               "scale retains first row and scroll offset");
        checkSummary(d,count,total);
        inspect(d,true);
    }
    // Jump outside the realized range in both directions to exercise recycled rows.
    moveTo(277);
    moveTo(65);
}

// Find the actual labels by their accessibility IDs, independent of the card layout.
C::TextBlock aboutLabel(X::DependencyObject const& node,winrt::hstring const& id){
    if(auto text=node.try_as<C::TextBlock>()){
        if(X::Automation::AutomationProperties::GetAutomationId(text)==id)return text;
    }
    using Tree=X::Media::VisualTreeHelper;
    const int count=Tree::GetChildrenCount(node);
    for(int i=0;i<count;++i){
        if(auto label=aboutLabel(Tree::GetChild(node,i),id))return label;
    }
    return nullptr;
}

C::Border settingsCard(Desktop& d,winrt::hstring const& id){
    for(auto const& child:d.settingsPage_.Children()){
        if(X::Automation::AutomationProperties::GetAutomationId(child)==id)
            return child.try_as<C::Border>();
    }
    return nullptr;
}

void checkSettingsWidth(HWND hwnd,const char* name){
    RECT client{};
    GetClientRect(hwnd,&client);
    const auto dpi=GetDpiForWindow(hwnd);
    const auto expected=MulDiv(popup_minimum::SettingsWidth,dpi,96);
    fprintf(logFile,"settings client: actual=%ldpx expected=%dpx dpi=%u\n",client.right,expected,dpi);
    expect(dpi&&std::abs(client.right-expected)<=1,name);
}

void checkThermalLayout(Desktop& d){
    auto general=settingsCard(d,L"SettingsCard"),thermal=settingsCard(d,L"ThermalSurface"),about=settingsCard(d,L"AboutCard");
    expect(general&&thermal&&about&&thermal!=general&&thermal!=about,
           "general, temperature and About are separate top-level cards");
    if(!general||!thermal||!about)return;
    auto content=thermal.Child().as<C::StackPanel>().Children();
    expect(content.Size()>=2&&content.GetAt(0)==d.thermalExpander_.header&&thermal.Style()==about.Style()&&
           thermal.CornerRadius()==about.CornerRadius()&&thermal.BorderThickness()==about.BorderThickness()&&
           thermal.BorderThickness().Top>0&&thermal.CornerRadius().TopLeft>0,
           "temperature expander has its own rounded About-style border");
    auto origin=[&](C::Border const& b){return b.TransformToVisual(d.settingsPage_).TransformPoint({0,0});};
    const auto a=origin(general),b=origin(thermal),c=origin(about);
    const auto upper=b.Y-a.Y-general.ActualHeight(),lower=c.Y-b.Y-thermal.ActualHeight();
    fprintf(logFile,"cards: general=%.1f thermal=%.1f about=%.1f gaps=%.1f/%.1f DIP\n",
            general.ActualHeight(),thermal.ActualHeight(),about.ActualHeight(),upper,lower);
    expect(std::abs(b.X-a.X)<=1&&std::abs(b.X-c.X)<=1&&
           std::abs(thermal.ActualWidth()-general.ActualWidth())<=1&&
           std::abs(thermal.ActualWidth()-about.ActualWidth())<=1&&
           std::abs(upper-8)<=1&&std::abs(lower-8)<=1,
           "temperature card keeps matching edges and 8 DIP gaps on both sides");
    if(!d.thermalExpander_.IsExpanded()&&!d.settingsAbout_.IsExpanded())
        expect(std::abs(thermal.ActualHeight()-about.ActualHeight())<=1,
               "folded temperature and About cards share one header height");
}

void captureFrames(HWND hwnd,FILE* stamps,const char* folder,unsigned& frame,unsigned duration,unsigned interval=34){
    if(!stamps){pump(duration);return;}
    const auto start=GetTickCount64();
    do{
        char filename[80];
        std::snprintf(filename,sizeof filename,"%s/frame%03u.bmp",folder,frame++);
        const auto now=GetTickCount64();
        shot(hwnd,filename,0);
        std::fprintf(stamps,"%llu %s\n",now,filename);
        const auto elapsed=GetTickCount64()-now;
        pump(elapsed<interval?int(interval-elapsed):1);
    }while(GetTickCount64()-start<duration);
}

// Drive the real About card with data only. Never invoke a network or restart action.
void previewUpdates(Desktop& d,HWND hwnd){
    using Phase=tb::update::Phase;
    auto state=[&](Phase p,int percent=0,std::wstring reason={}){
        d.updater_.preview(p,std::move(reason),percent);
        d.RefreshUpdateUI();
    };
    auto visible=[](auto const& e){return e.Visibility()==X::Visibility::Visible;};
    auto button=[&](){return winrt::unbox_value<winrt::hstring>(d.updateCheck_.Content());};
    expect(!d.settingsAbout_.IsExpanded()&&d.updater_.phase()==Phase::Idle,"opening settings is offline");
    d.settingsAbout_.IsExpanded(true);
    pump(550);
    checkThermalLayout(d);
    const auto about=settingsCard(d,L"AboutCard");
    const auto product=aboutLabel(about,L"AboutProduct");
    const auto credits=aboutLabel(about,L"AboutCredits");
    const auto version=L"版本 "+tb::update::currentVersion()+L"   ·   作者 Farewell";
    expect(product&&product.IsLoaded()&&product.Text()==L"Taskbar Monitor"&&product.FontSize()==18&&
           !product.IsTextTrimmed(),"Taskbar Monitor rests at 18 DIP");
    expect(credits&&credits.Text()==hstring{version}&&!credits.IsTextTrimmed(),"About shows version and author");
    expect(d.updater_.phase()==Phase::Idle&&button()==L"检查更新"&&d.updateCheck_.IsEnabled()&&
           !visible(d.updateProgress_), "About opens without checks, downloads or a progress bar");
    RECT outer{},client{};
    GetWindowRect(hwnd,&outer);GetClientRect(hwnd,&client);
    const UINT dpi=GetDpiForWindow(hwnd);
    const int nc=outer.right-outer.left-client.right;
    const int minimum=MulDiv(popup_minimum::SettingsWidth,dpi,96);
    MINMAXINFO track{};SendMessageW(hwnd,WM_GETMINMAXINFO,0,reinterpret_cast<LPARAM>(&track));
    expect(std::abs(track.ptMinTrackSize.x-nc-minimum)<=1,"settings enforces 550 DIP client minimum");
    expect(popup_minimum::Bounds({1,1},144,{24,32},{2000,1100},false).x==849,
           "settings minimum respects 150 percent scale");
    expect(popup_minimum::Bounds({1,1},96,{16,32},{500,800},false).x==500,
           "small screens still fit the work area");
    expect(!!SetWindowPos(hwnd,nullptr,0,0,minimum+nc,outer.bottom-outer.top,
                         SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOZORDER),"resize to minimum width");
    pump(430);GetClientRect(hwnd,&client);
    expect(std::abs(client.right-minimum)<=1,"minimum settings client width applied");
    auto position=[&](auto const& el){
        return el.TransformToVisual(d.settingsScroll_).TransformPoint({0,0});
    };
    const auto meta=d.updateProgress_.Parent().as<C::Grid>();
    C::Image icon{nullptr};
    for(auto const& child:meta.Children())if(auto image=child.try_as<C::Image>())icon=image;
    expect(icon&&icon.IsLoaded(),"About icon participates in real layout");
    const auto anchor=position(icon);
    const auto idleY=position(credits).Y;
    const auto buttonY=position(d.updateCheck_).Y;
    auto fits=[&]{
        auto label=position(product),info=position(credits),action=position(d.updateCheck_);
        const auto logo=position(icon);
        expect(std::abs(logo.Y-anchor.Y)<1&&std::abs(action.Y-buttonY)<1,"icon and button stay fixed during updates");
        const bool busy=visible(d.updateProgress_);
        expect(product.FontSize()==(busy?16:18)&&std::abs(label.Y-logo.Y-(busy?0.f:3.f))<1,
               "larger resting title shrinks to the icon top during a transfer");
        auto mid=action.Y+d.updateCheck_.ActualHeight()/2;
        expect(action.X>=info.X+credits.ActualWidth()&&action.X+d.updateCheck_.ActualWidth()<=d.settingsScroll_.ActualWidth()-20,
               "button to right of product details with no overlap");
        expect(mid>=label.Y&&mid<=info.Y+credits.ActualHeight()&&
               mid>position(d.settingsAboutLabel_).Y+d.settingsAboutLabel_.ActualHeight(),
               "button vertically centered in logo row, never in disclosure header");
        expect(!product.IsTextTrimmed()&&!credits.IsTextTrimmed()&&
               info.Y+credits.ActualHeight()<=d.settingsScroll_.ActualHeight()+1,"product row fully visible");
        if(visible(d.updateProgress_)){
            const auto bar=position(d.updateProgress_);
            const double right=bar.X+d.updateProgress_.ActualWidth();
            const double gap=action.X-right;
            expect(std::abs(bar.X-info.X)<1&&std::abs(bar.X-label.X)<1&&
                   bar.Y>=info.Y+credits.ActualHeight()-1,
                   "progress begins beneath version, outside the icon column");
            // TextBlock.ActualWidth may shrink to the individual glyph run.
            // The layout column extends from the version's left edge to the button gutter.
            std::fprintf(logFile,"about y: icon [%.1f, %.1f), title %.1f, credits %.1f -> %.1f, track [%.1f, %.1f)\n",
                         double(logo.Y),logo.Y+icon.ActualHeight(),double(label.Y),double(idleY),double(info.Y),
                         double(bar.Y),bar.Y+d.updateProgress_.ActualHeight());
            expect(std::abs(logo.Y+icon.ActualHeight()-bar.Y-d.updateProgress_.ActualHeight())<1,
                   "progress bottom follows the icon bottom");
            expect(std::abs(info.Y-idleY+Desktop::creditLift)<1,"busy caption moves up by the requested lift");
            const auto column=meta.ColumnDefinitions().GetAt(1);
            expect(C::Grid::GetColumn(d.updateProgress_)==1&&C::Grid::GetColumnSpan(d.updateProgress_)==1&&
                   column.ActualWidth()>0&&std::abs(d.updateProgress_.ActualWidth()-column.ActualWidth())<1,
                   "progress occupies exactly the middle column");
            expect(std::abs(gap-meta.ColumnSpacing())<1&&std::abs(gap-14)<1,
                   "progress keeps the full button gutter");
            std::fprintf(logFile,"update geometry: version x=%.1f, progress [%.1f, %.1f], button x=%.1f\n",
                         double(info.X),double(bar.X),right,double(action.X));
        }
        RECT now{};GetClientRect(hwnd,&now);
        expect(std::abs(now.bottom-client.bottom)<=1,"update status preserves card and window height");
    };
    fits();
    shot(hwnd,"about-dark.bmp");
    theme(hwnd,d.settingsScroll_,false);
    shot(hwnd,"about-light.bmp");
    const bool record=GetEnvironmentVariableW(L"MINE_CAPTURE_UPDATE",nullptr,0)>0;
    FILE* stamps=nullptr;
    if(record){
        CreateDirectoryW(L"motion",nullptr);
        stamps=fopen("motion/timing.txt","w");
        expect(stamps!=nullptr,"open animation timestamps");
    }
    unsigned frame=0;
    auto capture=[&](unsigned duration){captureFrames(hwnd,stamps,"motion",frame,duration);};
    if(record){capture(40);pump(550);}
    state(Phase::Checking);
    capture(1150);
    expect(visible(d.updateProgress_)&&d.updateProgress_.IsIndeterminate()&&!d.updateCheck_.IsEnabled()&&
           credits.Text()==hstring{version},"manual lookup gives indeterminate progress and blocks duplicate clicks");
    fits();shot(hwnd,"about-checking.bmp",0);
    state(Phase::Current);
    capture(390);
    expect(!visible(d.updateProgress_)&&credits.Text()==L"已是最新版本"&&button()==L"检查更新"&&
           d.updateCheck_.IsEnabled()&&d.creditTimer_,"current version appears in place of credits");
    fits();shot(hwnd,"about-current.bmp",0);
    pump(2450);capture(650);
    expect(!d.creditTimer_&&credits.Text()==hstring{version},"current status smoothly restores version and author");
    expect(std::abs(position(credits).Y-idleY)<1,"caption returns to its original height after a successful lookup");
    if(stamps)std::fclose(stamps);
    state(Phase::Checking);pump(80);
    state(Phase::Downloading,37);pump(300);
    expect(visible(d.updateProgress_)&&!d.updateProgress_.IsIndeterminate()&&d.updateProgress_.Value()==37&&
           !d.updateCheck_.IsEnabled(),"download starts directly and shows actual progress");
    state(Phase::Downloading,68);pump(200);
    expect(d.updateProgress_.Value()==68&&std::wstring(credits.Text().c_str()).find(L"68%")!=std::wstring::npos,
           "new progress updates text and bar");
    fits();shot(hwnd,"about-download.bmp");
    theme(hwnd,d.settingsScroll_,true);
    shot(hwnd,"about-download-dark.bmp");
    const int wide=minimum+MulDiv(110,dpi,96);
    expect(!!SetWindowPos(hwnd,nullptr,0,0,wide+nc,outer.bottom-outer.top,
                          SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOZORDER),"stretch the updating window");
    pump(350);fits();
    expect(!!SetWindowPos(hwnd,nullptr,0,0,minimum+nc,outer.bottom-outer.top,
                          SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOZORDER),"restore settings width");
    pump(300);fits();
    theme(hwnd,d.settingsScroll_,false);
    state(Phase::Verifying,100);pump(280);
    expect(d.updateProgress_.IsIndeterminate()&&!d.updateCheck_.IsEnabled(),"verify before handoff");
    state(Phase::Installing,100);pump(320);
    expect(visible(d.updateProgress_)&&!d.updateCheck_.IsEnabled(),"installation does not offer another action");
    state(Phase::Idle);pump(270);
    state(Phase::Checking);pump(100);
    state(Phase::Failed,0,L"连接或下载超过 5 秒，请重试。");pump(320);
    expect(credits.Text()==L"连接或下载超过 5 秒，请重试。"&&button()==L"重试"&&!visible(d.updateProgress_)&&
           d.updateCheck_.IsEnabled(),"failure re-enables manual retry");
    fits();shot(hwnd,"about-timeout.bmp",0);
    state(Phase::Checking);state(Phase::Current);pump(310);
    state(Phase::Checking);pump(320);
    expect(!d.creditTimer_&&credits.Text()==hstring{version},"second click cancels previous reset timer");
    state(Phase::Downloading,42);
    d.settingsAbout_.IsExpanded(false);pump(400);
    for(int i=0;i<40&&(d.settingsResizeTimer_||d.settingsFitQueued_);++i)pump(10);
    expect(!d.settingsResizeTimer_&&!d.settingsFitQueued_,"About fold settles before the next drag");
}

// Measure the actual outer card and native client on the same UI turns. Capturing
// a bitmap can block a turn, so the optional movie is a separate open/close cycle.
void measureThermalFold(Desktop& d,HWND hwnd,RECT folded){
    const auto card=settingsCard(d,L"ThermalSurface");
    const double scale=GetDpiForWindow(hwnd)/96.;
    const bool animate=Desktop::SystemAnimations();
    struct Frame {double ms,card,client;};
    std::vector<Frame> frames;
    frames.reserve(64);
    bool widthHeld=true;
    using Time=std::chrono::steady_clock;
    const auto start=Time::now();
    auto observe=[&]{
        d.settingsScroll_.UpdateLayout();
        RECT r{};GetClientRect(hwnd,&r);
        widthHeld&=std::abs(r.right-folded.right)<=1;
        const double ms=std::chrono::duration<double,std::milli>(Time::now()-start).count();
        const double h=card.ActualHeight(),window=r.bottom/scale;
        if(frames.empty()||frames.back().card!=h||frames.back().client!=window)
            frames.push_back({ms,h,window});
    };
    observe();
    d.thermalExpander_.IsExpanded(false);
    observe();
    do{pump(5);observe();}while(Time::now()-start<std::chrono::milliseconds(600));
    const auto first=frames.front(),last=frames.back();
    const auto cardTravel=first.card-last.card,windowTravel=first.client-last.client;
    bool monotone=true;
    unsigned joint=0;
    double largestCardStep=0,largestClientStep=0,lag=0;
    fprintf(logFile,"fold: width=%ldpx animations=%d\n",folded.right,int(animate));
    for(size_t i=0;i<frames.size();++i){
        const auto& f=frames[i];
        fprintf(logFile,"fold %.1f ms: card=%.1f client=%.1f DIP\n",f.ms,f.card,f.client);
        if(!i)continue;
        const auto cardStep=frames[i-1].card-f.card,clientStep=frames[i-1].client-f.client;
        monotone&=cardStep>=-1&&clientStep>=-1;
        largestCardStep=(std::max)(largestCardStep,cardStep);
        largestClientStep=(std::max)(largestClientStep,clientStep);
        lag=(std::max)(lag,std::abs((first.card-f.card)-(first.client-f.client)));
        if(f.card<first.card-1&&f.card>last.card+1&&f.client<first.client-1&&f.client>last.client+1&&
           cardStep>0)++joint;
    }
    fprintf(logFile,"fold: joint=%u largest steps=%.1f/%.1f max lag=%.1f DIP\n",
            joint,largestCardStep,largestClientStep,lag);
    expect(widthHeld&&std::abs(last.client*scale-folded.bottom)<=1,
           "thermal fold preserves width and restores the original client height");
    expect(cardTravel>4&&windowTravel>4&&std::abs(cardTravel-windowTravel)<=2,
           "temperature card and native client shrink by the same amount");
    if(animate){
        expect(monotone&&joint>=2&&lag<=(std::max)(3.,cardTravel*0.3),
               "temperature card and client shrink together through intermediate heights");
        expect(largestCardStep<cardTravel*0.75&&largestClientStep<windowTravel*0.75,
               "neither card nor window jumps straight to its final height");
    }
}

void recordThermalMotion(Desktop& d,HWND hwnd){
    if(!GetEnvironmentVariableW(L"MINE_CAPTURE_UPDATE",nullptr,0))return;
    CreateDirectoryW(L"thermal-motion",nullptr);
    auto stamps=fopen("thermal-motion/timing.txt","w");
    expect(stamps!=nullptr,"open separate temperature animation timestamps");
    if(!stamps)return;
    unsigned frame=0;
    auto capture=[&](unsigned duration){captureFrames(hwnd,stamps,"thermal-motion",frame,duration,20);};
    capture(180);
    d.thermalExpander_.IsExpanded(true);capture(600);
    d.thermalExpander_.IsExpanded(false);capture(650);
    std::fclose(stamps);
}

void previewRightEdgeDrag(Desktop& d,HWND hwnd){
    DWORD owner{};
    if(!GetWindowThreadProcessId(hwnd,&owner)||owner!=GetCurrentProcessId()){
        expect(false,"resize only the isolated settings window");return;
    }
    RECT outer{},original{},wide{},expanded{};
    GetWindowRect(hwnd,&outer);GetClientRect(hwnd,&original);
    const int target=MulDiv(popup_minimum::SettingsWidth+110,GetDpiForWindow(hwnd),96);
    outer.right+=target-original.right;
    SendMessageW(hwnd,WM_ENTERSIZEMOVE,0,0);
    SendMessageW(hwnd,WM_SIZING,WMSZ_RIGHT,reinterpret_cast<LPARAM>(&outer));
    const auto resized=SetWindowPos(hwnd,nullptr,0,0,outer.right-outer.left,outer.bottom-outer.top,
                                    SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOZORDER|SWP_NOOWNERZORDER);
    SendMessageW(hwnd,WM_EXITSIZEMOVE,0,0);
    pump(250);GetClientRect(hwnd,&wide);
    fprintf(logFile,"drag: before=%ldx%ld, wanted=%d, after=%ldx%ld, native result=%d, outer=%ldx%ld\n",
            original.right,original.bottom,target,wide.right,wide.bottom,int(resized),
            outer.right-outer.left,outer.bottom-outer.top);
    expect(resized&&wide.right>original.right&&std::abs(wide.right-target)<=1&&
           std::abs(wide.bottom-original.bottom)<=1,"right-edge drag changes only the settings width");
    d.thermalExpander_.IsExpanded(true);
    pump(600);GetClientRect(hwnd,&expanded);
    expect(expanded.bottom>wide.bottom&&std::abs(expanded.right-wide.right)<=1,
           "temperature expansion still fits the height after a user width change");
    checkThermalLayout(d);
    measureThermalFold(d,hwnd,wide);
    checkThermalLayout(d);
    d.settingsAbout_.IsExpanded(true);
    pump(550);GetClientRect(hwnd,&expanded);
    expect(expanded.bottom>wide.bottom&&std::abs(expanded.right-wide.right)<=1,
           "About expansion also respects the user width and fits the height");
    d.settingsAbout_.IsExpanded(false);
    pump(500);GetClientRect(hwnd,&expanded);
    expect(std::abs(expanded.bottom-wide.bottom)<=1&&std::abs(expanded.right-wide.right)<=1,
           "About fold restores the widened client rectangle");
}

void previewThermal(Desktop& d,HWND hwnd){
    expect(!d.thermalExpander_.IsExpanded()&&d.thermalStatus_.Text()==L"暂无记录",
           "temperature history opens folded even when empty");
    auto inspect=[&](C::TextBlock const& text,bool hot){
        auto runs=text.Inlines();
        if(runs.Size()!=3)return false;
        for(int i=0;i!=3;++i){
            auto run=runs.GetAt(i).as<X::Documents::Run>();
            auto local=run.ReadLocalValue(X::Documents::TextElement::ForegroundProperty());
            if(i==1&&hot){
                if(!local||local==X::DependencyProperty::UnsetValue()||
                   run.Foreground().as<X::Media::SolidColorBrush>().Color()!=WarningInk)return false;
            }else if(local!=X::DependencyProperty::UnsetValue())return false;
        }
        return true;
    };
    const auto original=d.shown_.temperatureView;
    auto sample=[&](tb::TempFrameView view,bool hot){
        d.shown_.temperatureView=view;d.DrawOverview();
        auto compact=d.readout_.temperature(view,true);
        auto labels=ComparisonFixture;labels[4]=compact;
        d.panel_.Set(labels,d.readout_.temperatureHot(view));
        auto taskText=d.panel_.Surface().Children().GetAt(6).as<C::TextBlock>();
        expect(inspect(taskText,hot)&&inspect(d.overview_->items[2].value,hot),
               "only hot temperature digits use a local red brush in both views");
        expect(taskText.Text()==hstring{compact},"taskbar preserves numeric text and unit");
    };
    sample({tb::TempViewState::Fresh,85.},false);
    sample({tb::TempViewState::Fresh,100.},true);
    sample({tb::TempViewState::Unavailable,{}},false);
    sample({tb::TempViewState::Fresh,86.},true);
    tb::ThermalEvents log;
    log.recent={{1798703400,86.,9.,tb::EpisodeKind::HighTemperature},
                {1798697220,78.,24.,tb::EpisodeKind::CoreSpread}};
    expect(d.thermalJournal_.Set(log,d.settingsData_)&&!d.thermalJournal_.Set(log,d.settingsData_),
           "unchanged thermal episodes do not request another INI write");
    d.RefreshThermalRows();
    pump(350);
    expect(!d.thermalExpander_.IsExpanded()&&d.thermalCells_.empty()&&
           d.thermalStatus_.Text()==L"最近 2 条","folded history updates count without creating records");
    RECT before{},after{};GetClientRect(hwnd,&before);
    checkThermalLayout(d);
    if(d.CanUseWarmGeometry()){
        const auto& warm=d.warmGeometry_;
        const int predicted=warm.bounds.bottom-warm.bounds.top-warm.hChrome;
        expect(std::abs(predicted-before.bottom)<=1,"prewarmed height matches both folded cards");
    }
    shot(hwnd,"temperature-folded.bmp");
    expect(X::VisualStateManager::GoToState(d.thermalExpander_.arrow,L"PointerOver",false),
           "arrow exposes native pointer-over state");
    shot(hwnd,"temperature-arrow-hover.bmp",100);
    X::VisualStateManager::GoToState(d.thermalExpander_.arrow,L"Normal",false);
    d.thermalExpander_.IsExpanded(true);pump(650);GetClientRect(hwnd,&after);
    expect(d.thermalCells_.size()==2&&d.thermalCells_[0][1].Text()==L"86 °C"&&
           d.thermalCells_[1][3].Text()==L"温差过大"&&after.bottom>before.bottom,
           "expanding history shows the stored episodes and fits the window");
    checkThermalLayout(d);
    shot(hwnd,"temperature-details.bmp");
    theme(hwnd,d.settingsScroll_,true);
    shot(hwnd,"temperature-dark.bmp");
    sample({tb::TempViewState::Fresh,85.},false);
    measureThermalFold(d,hwnd,before);GetClientRect(hwnd,&after);
    expect(std::abs(after.bottom-before.bottom)<=1,"folding history restores original window height");
    checkThermalLayout(d);
    recordThermalMotion(d,hwnd);
    sample(original,false);
}

void previewConstrainedWindow(Desktop& d,HWND hwnd){
    RECT initial{},client{};GetWindowRect(hwnd,&initial);GetClientRect(hwnd,&client);
    const auto dpi=GetDpiForWindow(hwnd);
    MONITORINFO monitor{sizeof(monitor)};
    expect(GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&monitor),"settings work area available");
    const int gap=MulDiv(8,dpi,96);
    const int below=monitor.rcWork.bottom-gap;
    const int chrome=initial.bottom-initial.top-client.bottom;
    RECT shortBox=initial;
    shortBox.bottom=shortBox.top+chrome+MulDiv(375,dpi,96);
    SendMessageW(hwnd,WM_ENTERSIZEMOVE,0,0);
    SendMessageW(hwnd,WM_SIZING,WMSZ_BOTTOM,reinterpret_cast<LPARAM>(&shortBox));
    SetWindowPos(hwnd,nullptr,initial.left,below-(shortBox.bottom-shortBox.top),
                 initial.right-initial.left,shortBox.bottom-shortBox.top,SWP_NOZORDER|SWP_NOACTIVATE);
    SendMessageW(hwnd,WM_EXITSIZEMOVE,0,0);
    pump(200);
    RECT small{},expanded{},size{};GetWindowRect(hwnd,&small);
    expect(small.bottom-small.top<initial.bottom-initial.top,"dragging height can leave an initially short window");
    d.thermalExpander_.IsExpanded(true);
    d.settingsAbout_.IsExpanded(true);
    pump(560);
    GetWindowRect(hwnd,&expanded);GetClientRect(hwnd,&size);
    fprintf(logFile,"edge: top %ld -> %ld, bottom %ld (work bottom %ld), client %ld x %ld, overflow=%.1f\n",
            small.top,expanded.top,expanded.bottom,monitor.rcWork.bottom,size.right,size.bottom,d.settingsScroll_.ScrollableHeight());
    expect(size.right==client.right&&size.bottom>client.bottom&&expanded.top<small.top&&
           expanded.bottom<=monitor.rcWork.bottom&&expanded.top>=monitor.rcWork.top,
           "expanding both cards restores height and grows upward near screen bottom");
    expect(d.settingsScroll_.ScrollableHeight()<1.5||
           expanded.bottom-expanded.top>=monitor.rcWork.bottom-monitor.rcWork.top-2*gap,
           "only a work-area constraint can leave content scrolling");
    shot(hwnd,"settings-both.bmp",0);
    // Reverse before completion. Neither the animation nor a stale queued fit
    // may close the drawer that was just opened again.
    d.thermalExpander_.IsExpanded(false);pump(80);
    d.thermalExpander_.IsExpanded(true);pump(450);
    RECT again{};GetClientRect(hwnd,&again);
    expect(std::abs(again.bottom-size.bottom)<=1&&again.right==size.right&&d.thermalExpander_.IsExpanded(),
           "reversed disclosure returns to its fully expanded height");
    d.settingsAbout_.IsExpanded(false);d.thermalExpander_.IsExpanded(false);pump(500);
    GetClientRect(hwnd,&again);
    expect(again.right==client.right&&std::abs(again.bottom-client.bottom)<=1,
           "short-window recovery retains width and returns to folded natural height");
}

void exercise(Desktop& d){
    previewHost=&d;
    constexpr unsigned mib[]{1230,100,7560,10,3290,530,10240,52,0};
    constexpr unsigned share[]{18,64,9,32,27,42,12,75,0};
    int first=Today()/100*100+28;
    Bytes total=0;
    for(int i=0;i<9;++i){
        Bytes n=Bytes(mib[i])*1024*1024,up=n*share[i]/100;
        d.state_.traffic.emplace(first-i,Traffic{up,n-up,0});
        total+=n;
    }
    // Exercise the other popup with no settings interaction or active sampler.
    d.WarmSettingsGeometry();
    d.Settings();
    auto settingsHwnd=d.HostWindow(d.settings_);
    d.settingsScroll_.IsHitTestVisible(false);
    EnableWindow(settingsHwnd,FALSE);
    pump(700);
    checkSettingsWidth(settingsHwnd,"initial settings client width matches the 550 DIP minimum");
    checkCaption(settingsHwnd,d.settingsScroll_);
    for(const auto& item:d.overview_->items){
        expect(!C::ToolTipService::GetToolTip(item.plot)&&!C::ToolTipService::GetToolTip(item.plot.Parent()),
               "settings plots have no count or duration tooltip");
    }
    for(auto* view:{&d.thermalExpander_,&d.settingsAbout_}){
        expect(!view->header.Background()&&view->arrow.IsTabStop()&&view->arrow.ActualWidth()<=36,
               "only the compact disclosure button has a hover surface");
    }
    auto feedOverview=[&](unsigned seq,bool valid){
        tb::Snapshot frame{};frame.sequence=seq;frame.at=10000+400*seq;
        frame.cpu=20.+(seq*17)%55;frame.ram=45.+(seq*7)%15;
        frame.temperatureView={valid?tb::TempViewState::Fresh:tb::TempViewState::Held,45.+(seq*3)%12};
        d.overviewHistory_.Observe(frame);
        d.shown_=frame;
        d.readout_.observe(frame,frame.at);
        d.DrawOverview();
    };
    for(unsigned i=1;i<25;i++)feedOverview(i,i!=10&&i!=11);
    pump(120);
    expect(d.overview_->items[2].drawn==2&&d.overview_->items[0].drawn==1,
           "held readings split the temperature plot only");
    auto before=d.overview_->items[0].projection.revision;
    d.OverviewWindowSize(SIZE_MINIMIZED);feedOverview(25,true);
    expect(d.overview_->items[0].projection.revision==before,"minimized view defers drawing");
    d.OverviewWindowSize(SIZE_RESTORED);
    expect(d.overview_->items[0].projection.revision==d.overviewHistory_.series[0].revision,
           "restore paints the newest values immediately");
    shot(settingsHwnd,"settings-system.bmp");
    theme(settingsHwnd,d.settingsScroll_,false);
    shot(settingsHwnd,"settings-light.bmp");
    previewThermal(d,settingsHwnd);
    shot(settingsHwnd,"settings-dark.bmp");
    previewUpdates(d,settingsHwnd);
    previewRightEdgeDrag(d,settingsHwnd);
    previewConstrainedWindow(d,settingsHwnd);

    d.History();
    pump(700);
    d.settings_.Close();
    pump();
    d.ReleaseClosedDesktopWindows();
    expect(!d.settings_,"settings closed");
    expect(!d.updateCredits_&&!d.updateProgress_&&!d.updateCheck_&&!d.updateOutgoing_&&!d.creditTimer_&&!d.updateCaption_&&!d.updateProduct_,
           "closing settings releases the inline update view");
    // Force the measured (uncached) path after the wide manual resize.
    d.warmGeometry_={};
    // Hold the history window open while the settings view is rebuilt.
    d.Settings();
    d.settingsScroll_.IsHitTestVisible(false);
    EnableWindow(d.HostWindow(d.settings_),FALSE);
    pump(450);
    checkSettingsWidth(d.HostWindow(d.settings_),"reopened settings returns to the 550 DIP client width");
    expect(!d.thermalExpander_.IsExpanded()&&d.thermalStatus_.Text()==L"最近 2 条",
           "reopened settings restores the folded journal and count");
    expect(!d.settingsAbout_.IsExpanded()&&d.updater_.phase()==tb::update::Phase::Downloading,
           "reopening settings does not initiate another transfer");
    d.settingsAbout_.IsExpanded(true);
    pump(550);
    expect(d.updateProgress_.Value()==42&&!d.updateCheck_.IsEnabled()&&
           d.updateProgress_.Visibility()==X::Visibility::Visible,"recreated About reflects existing download");
    d.updater_.preview(tb::update::Phase::Idle,L"");
    d.RefreshUpdateUI();
    d.settings_.Close();
    pump();
    d.ReleaseClosedDesktopWindows();
    expect(!d.settings_,"reopened settings closed");
    expect(!d.sampler_&&!d.prefsWanted_,"preview left sampler and preferences untouched");
    auto hwnd=d.HostWindow(d.history_);
    auto scroll=d.history_.Content().as<C::ScrollViewer>();
    checkCaption(hwnd,scroll);
    shot(hwnd,"history-system.bmp");
    auto page=scroll.Content().as<C::Grid>();
    auto tabs=page.Children().GetAt(0).as<C::SelectorBar>();
    auto content=page.Children().GetAt(1).as<C::Grid>();
    auto filters=content.Children().GetAt(0).as<C::StackPanel>();
    auto period=filters.Children().GetAt(1).as<C::ComboBox>();
    auto mode=filters.Children().GetAt(3).as<C::ComboBox>();
    expect(!d.monthTotal_,"list first open defers calendar construction");
    expect(period.Items().Size()==5&&period.SelectedIndex()==0,"daily default");
    expect(mode.Items().Size()==3&&mode.SelectedIndex()==2,"balanced default");
    checkSummary(d,9,total);
    period.SelectedIndex(1);period.SelectedIndex(4);period.SelectedIndex(2);
    pump(380);
    expect(d.displayedHistoryPeriod_==2&&d.historyRows_.size()==1,
           "burst of period changes accepts only the final projection");
    period.SelectedIndex(0);pump(350);
    checkSummary(d,9,total);
    theme(hwnd,scroll,false);
    double sample[3]{};
    const char* files[]{"linear.bmp","log.bmp","balanced.bmp"};
    for(int i:{2,0,1,2}){
        if(mode.SelectedIndex()!=i)mode.SelectedIndex(i);
        pump();
        expect(d.displayedHistoryScale_==i&&d.historyRows_.size()==9,"scale selection and snapshot");
        if(d.historyRows_.size()==9){
            sample[i]=d.HistoryFraction(d.historyRows_[1]);
            expect(d.HistoryFraction(d.historyRows_[6])==1&&d.HistoryFraction(d.historyRows_[8])==0,"exact peak and zero");
            bool exact=true;
            for(int j=0;j<9;++j){
                auto const& t=d.state_.traffic.at(first-j);
                auto const& text=d.historyRows_[j].text;
                exact&=text[1]==Amount(t.upload)&&text[2]==Amount(t.download)&&text[3]==Amount(Total(t));
            }
            expect(exact,"upload, download and total unaffected by scale");
        }
        inspect(d);
        if(i!=2||sample[1]==0)shot(hwnd,files[i]);
    }
    expect(sample[0]<sample[2]&&sample[2]<sample[1],"100 MiB falls between linear and log");
    theme(hwnd,scroll,true);
    shot(hwnd,"dark.bmp");
    theme(hwnd,scroll,false);
    for(int p:{1,2,3,4,0}){
        if(p==1){period.IsDropDownOpen(true);pump(150);}
        period.SelectedIndex(p);
        if(period.IsDropDownOpen())period.IsDropDownOpen(false);
        pump();
        size_t count=d.historyRows_.size();
        expect(d.displayedHistoryPeriod_==p&&d.displayedHistoryScale_==2,"period changed, scale preserved");
        expect(p==0?count==9:p==1?(count==2||count==3):count==1,"period grouping");
        checkSummary(d,count,total);
        if(p>=2&&count==1)expect(d.historyRows_[0].text[3]==Amount(total),"aggregate total");
    }
    tabs.SelectedItem(tabs.Items().GetAt(1));
    pump(450);
    expect(d.historyCalendar_&&std::wstring(d.monthTotal_.Text().c_str()).find(Amount(total))!=std::wstring::npos,
           "calendar shows current month and same total");
    expect(d.historySummary_.Visibility()==X::Visibility::Collapsed,"summary hidden in calendar");
    shot(hwnd,"calendar.bmp");
    theme(hwnd,scroll,true);
    expect(d.monthTotal_.ActualTheme()==X::ElementTheme::Dark,"calendar inherits dark theme");
    shot(hwnd,"calendar-dark.bmp");
    theme(hwnd,scroll,false);
    expect(d.monthTotal_.ActualTheme()==X::ElementTheme::Light,"calendar restores light theme");
    tabs.SelectedItem(tabs.Items().GetAt(0));
    pump(450);
    expect(!d.historyCalendar_&&mode.SelectedIndex()==2,"back to balanced list");
    checkSummary(d,9,total);
    RECT outer{},client{};
    GetWindowRect(hwnd,&outer);
    GetClientRect(hwnd,&client);
    int width=MulDiv(popup_minimum::HistoryWidth,GetDpiForWindow(hwnd),96)+outer.right-outer.left-client.right;
    expect(!!SetWindowPos(hwnd,nullptr,0,0,width,outer.bottom-outer.top,
        SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOZORDER),"resize to minimum client width");
    pump();
    expect(filters.ActualWidth()+22<=content.ActualWidth()+1,"filters fit compact width");
    inspect(d);
    shot(hwnd,"compact.bmp");
    longHistory(d,mode);
    d.state_.traffic.clear();
    d.displayedHistoryPeriod_=d.displayedHistoryScale_=-1;
    d.RequestHistory();
    d.historyList_.UpdateLayout();
    pump(500);
    expect(d.historyRows_.size()==1&&d.historyRows_[0].empty&&d.HistoryFraction(d.historyRows_[0])==0,"empty snapshot");
    expect(d.historySummary_.Text().empty(),"empty snapshot clears summary");
    inspect(d);
    shot(hwnd,"empty.bmp");
    d.history_.Close();
    pump();
    d.ReleaseClosedDesktopWindows();
    expect(!d.history_,"history closed");
    previewHost=nullptr;
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int){
    using namespace taskbar;
    logFile=fopen("results.txt","w");
    if(!logFile)return 90;
    try{
        tb::Framework framework;
        winrt::check_hresult(framework.open());
        winrt::init_apartment(winrt::apartment_type::single_threaded);
        {
            auto queue=UI::Dispatching::DispatcherQueueController::CreateOnCurrentThread();
            auto app=winrt::make<tb::App>();
            auto manager=H::WindowsXamlManager::InitializeForCurrentThread();
            X::Application::Current().Resources().MergedDictionaries().Append(C::XamlControlsResources());
            { Desktop desktop(instance);exercise(desktop); }
            manager.Close();
            queue.ShutdownQueue();
        }
        winrt::uninit_apartment();
    }catch(winrt::hresult_error const& e){
        fprintf(logFile,"ERROR %08x %s\n",int(e.code()),winrt::to_string(e.message()).c_str());
        ++failures;
    }catch(std::exception const& e){
        fprintf(logFile,"ERROR %s\n",e.what());
        ++failures;
    }catch(...){
        fprintf(logFile,"ERROR unexpected exception\n");
        ++failures;
    }
    fprintf(logFile,"failures=%d\n",failures);
    fclose(logFile);
    return failures;
}
