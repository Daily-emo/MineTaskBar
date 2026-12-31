// Native Settings view helpers; included inside Desktop so state changes stay on its UI thread.
    static void SettingsId(X::DependencyObject const& e,std::wstring_view id){
        X::Automation::AutomationProperties::SetAutomationId(e,hstring{id});
    }
    C::TextBlock DetailText(std::wstring_view s,const wchar_t* role=L"SettingsRowLabel") const{
        C::TextBlock text;text.Text(hstring{s});
        text.Style(SettingsStyle(role));
        return text;
    }
    static std::wstring EventTime(uint64_t ticks){
        FILETIME utc{DWORD(ticks),DWORD(ticks>>32)}; SYSTEMTIME u{},local{};
        if(!FileTimeToSystemTime(&utc,&u)||!SystemTimeToTzSpecificLocalTime(nullptr,&u,&local))return L"—";
        wchar_t b[36]{};
        swprintf(b,36,L"%04u-%02u-%02u  %02u:%02u:%02u",unsigned(local.wYear),unsigned(local.wMonth),
                 unsigned(local.wDay),unsigned(local.wHour),unsigned(local.wMinute),unsigned(local.wSecond));
        return b;
    }
    static std::wstring EventDegrees(int32_t milli){
        if(milli<0)return L"—";
        auto value=std::to_wstring(milli/1000);
        if(const auto rem=milli%1000){
            auto digits=std::to_wstring(1000+rem).substr(1);
            while(!digits.empty()&&digits.back()==L'0')digits.pop_back();
            value+=L"."+digits;
        }
        return value+L" °C";
    }
    void PrepareEventText(bool force){
        const auto& rows=thermalJournal_.Rows();
        for(size_t i=0;i<rows.count;++i){
            auto& ready=preparedEvents_[i];auto const& next=rows.items[i];
            if(!force&&ready.input==next)continue;
            if(force||ready.input.utcFileTime!=next.utcFileTime)ready.text[0]=EventTime(next.utcFileTime);
            if(force||ready.input.peakMilli!=next.peakMilli)ready.text[1]=EventDegrees(next.peakMilli);
            if(force||!ready.input.utcFileTime||ready.input.maxSpreadMilli!=next.maxSpreadMilli)ready.text[2]=EventDegrees(next.maxSpreadMilli);
            ready.text[3]=next.kind==tb::EpisodeKind::CoreSpread?L"温差过大":L"高温";
            ready.input=next;
        }
    }
    HWND SettingsMonitorAnchor() const noexcept {
        return tray_.hwnd&&IsWindow(tray_.hwnd)?tray_.hwnd:GetForegroundWindow();
    }
    void WarmSettingsGeometry(){
        const auto anchor=SettingsMonitorAnchor();
        const auto monitor=MonitorFromWindow(anchor,MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};mi.cbSize=sizeof(mi);
        if(!GetMonitorInfoW(monitor,&mi)){warmGeometry_={};return;}
        UINT dpi=anchor?GetDpiForWindow(anchor):0;if(!dpi)dpi=GetDpiForSystem();
        bool common=false;
        try{common=std::abs(winrt::Windows::UI::ViewManagement::UISettings().TextScaleFactor()-1.)<0.001;}catch(...){}
        if(warmGeometry_.monitor==monitor&&warmGeometry_.dpi==dpi&&EqualRect(&mi.rcWork,&warmGeometry_.work)&&
           warmGeometry_.commonScale==common)return;
        // These are the same native view metrics as the markup: min rows, dividers,
        // page and card padding, actual 96-DPI Body/Caption line boxes. Non-default
        // scaling, small widths and unfamiliar chrome take the native measurement path.
        constexpr int overview=16+28+4+36+16,groups=4*54+3+2;
        constexpr int inset=16+18, alertHeader=1+50, collapsedAbout=8+2+48;
        RECT shell{0,0,0,0};
        if(!AdjustWindowRectExForDpi(&shell,WS_OVERLAPPEDWINDOW,FALSE,0,dpi)){warmGeometry_={};return;}
        const int wc=shell.right-shell.left,hc=shell.bottom-shell.top;
        const auto area=mi.rcWork;const int pad=MulDiv(8,dpi,96),desiredWidth=MulDiv(552,dpi,96)+wc;
        const int w=(std::min)(desiredWidth,int(area.right-area.left)-2*pad);
        const int h=(std::min)(MulDiv(overview+groups+inset+alertHeader+collapsedAbout,dpi,96)+hc,int(area.bottom-area.top)-2*pad);
        const int x=area.left+(area.right-area.left-w)/2, y=area.top+(area.bottom-area.top-h)/2;
        // Pixel-rounded line boxes can differ at fractional scale; only an integer multiple
        // of 96 with normal system text is sufficiently predictable without a measured cache.
        warmGeometry_={monitor,area,{x,y,x+w,y+h},dpi,wc,hc,common&&w==desiredWidth&&dpi%96==0};
    }
    void QueueWarmSettings(){
        if(warmQueued_||!alive_)return;
        auto q=UI::Dispatching::DispatcherQueue::GetForCurrentThread();if(!q)return;
        warmQueued_=true;std::weak_ptr<int> alive=alive_;
        if(!q.TryEnqueue(UI::Dispatching::DispatcherQueuePriority::Low,[this,alive]{
            if(!alive.lock())return;warmQueued_=false;WarmSettingsGeometry();
        }))warmQueued_=false;
    }
    bool CanUseWarmGeometry() const {
        const auto& p=warmGeometry_;
        if(!p.monitor||!p.commonScale)return false;
        const auto anchor=SettingsMonitorAnchor();const auto monitor=MonitorFromWindow(anchor,MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};mi.cbSize=sizeof(mi);
        return p.monitor==monitor&&GetMonitorInfoW(monitor,&mi)&&EqualRect(&mi.rcWork,&p.work)&&
               (!anchor||GetDpiForWindow(anchor)==p.dpi);
    }
    bool WarmRectMatchesHiddenWindow(HWND hwnd) const {
        if(!CanUseWarmGeometry()||!hwnd||GetDpiForWindow(hwnd)!=warmGeometry_.dpi||
           MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST)!=warmGeometry_.monitor)return false;
        RECT r{},c{};if(!GetWindowRect(hwnd,&r)||!GetClientRect(hwnd,&c))return false;
        return EqualRect(&r,&warmGeometry_.bounds)&&(r.right-r.left-c.right+c.left)==warmGeometry_.wChrome&&
               (r.bottom-r.top-c.bottom+c.top)==warmGeometry_.hChrome;
    }
    void RefreshThermalRows(bool opening=false){
        if(!thermalTable_)return;
        const auto& rows=thermalJournal_.Rows();
        const std::wstring status=thermalJournal_.ReadFailed()?L"异常记录读取失败":
                          thermalJournal_.WriteFailed()?L"异常记录保存失败":rows.count?L"最近 "+std::to_wstring(rows.count)+L" 条":L"暂无记录";
        const bool changedContent=thermalCells_.size()!=rows.count||thermalStatus_.Text()!=status;
        if(thermalStatus_.Text()!=status)thermalStatus_.Text(hstring{status});
        if(!opening&&!thermalExpander_.IsExpanded())return;
        PrepareEventText(false);
        thermalEmpty_.Visibility(rows.count?X::Visibility::Collapsed:X::Visibility::Visible);
        const auto visibility=rows.count?X::Visibility::Visible:X::Visibility::Collapsed;
        if(thermalTable_.Visibility()!=visibility)thermalTable_.Visibility(visibility);
        if(thermalCells_.size()!=rows.count){
            thermalTable_.Children().Clear();thermalTable_.RowDefinitions().Clear();thermalCells_.clear();
            if(rows.count){
                fluent::Row(thermalTable_);
                const wchar_t* heads[]={L"发生时间",L"最高温度",L"最大温差",L"类型"};
                for(int j=0;j<4;j++){
                    auto v=DetailText(heads[j],L"SettingsDetailSecondary");v.TextWrapping(X::TextWrapping::Wrap);
                    if(j)v.HorizontalAlignment(X::HorizontalAlignment::Right);
                    fluent::Put(thermalTable_,v,j,0);
                }
                for(size_t i=0;i<rows.count;++i){
                    fluent::Row(thermalTable_);
                    std::array<C::TextBlock,4> cells{DetailText(L""),DetailText(L""),DetailText(L""),DetailText(L"")};
                    for(int j=0;j<4;j++){
                        auto& v=cells[size_t(j)];v.TextWrapping(X::TextWrapping::Wrap);
                        v.VerticalAlignment(X::VerticalAlignment::Center);v.IsTextSelectionEnabled(true);
                        if(j)v.HorizontalAlignment(X::HorizontalAlignment::Right);
                        SettingsId(v,L"Thermal"+std::to_wstring(i)+L"_"+std::to_wstring(j));
                        fluent::Put(thermalTable_,v,j,int(i)+1);
                    }
                    thermalCells_.push_back(std::move(cells));
                }
            }
        }
        for(size_t i=0;i<rows.count;++i){
            const auto& s=preparedEvents_[i].text;
            for(size_t j=0;j<4;++j)if(thermalCells_[i][j].Text()!=s[j])thermalCells_[i][j].Text(s[j]);
        }
        if(changedContent)SettingsContentChanged();
    }
    // Render the same multi-resolution icon as the title bar. DrawIconEx on a
    // clear 32-bit DIB yields the premultiplied BGRA pixels WriteableBitmap needs.
    void LoadAboutLogo(C::Image const& logo) const {
        if(logo.Source())return;
        constexpr int side=88;
        constexpr size_t bytes=side*side*4;
        X::Media::Imaging::WriteableBitmap image(side,side);
        auto pixels=image.PixelBuffer();
        auto dest=pixels.data();if(!dest||pixels.Length()<bytes)return;
        auto icon=static_cast<HICON>(LoadImageW(exe_,MAKEINTRESOURCEW(101),IMAGE_ICON,side,side,LR_DEFAULTCOLOR));
        if(!icon)return;
        BITMAPINFO bitmap{};auto& h=bitmap.bmiHeader;
        h.biSize=sizeof(h);h.biWidth=side;h.biHeight=-side;
        h.biPlanes=1;h.biBitCount=32;h.biCompression=BI_RGB;
        void* buffer=nullptr;
        const auto dc=CreateCompatibleDC(nullptr);
        auto dib=dc?CreateDIBSection(dc,&bitmap,DIB_RGB_COLORS,&buffer,nullptr,0):nullptr;
        bool drawn=false;
        if(dib&&buffer){
            auto previous=SelectObject(dc,dib);
            if(previous&&previous!=HGDI_ERROR){
                std::memset(buffer,0,bytes);
                drawn=DrawIconEx(dc,0,0,icon,side,side,0,nullptr,DI_NORMAL)!=FALSE;
                GdiFlush();
                if(drawn)std::memcpy(dest,buffer,bytes);
                SelectObject(dc,previous);
            }
        }
        if(dc)DeleteDC(dc);
        if(dib)DeleteObject(dib);
        DestroyIcon(icon);
        if(drawn){image.Invalidate();logo.Source(image);}
    }
#include "settings_update.inc"
    static C::Expander SettingsDisclosure(){
        auto expander=X::Markup::XamlReader::Load(LR"xml(<Expander xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
          xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml" Background="Transparent" BorderThickness="0">
          <Expander.Resources>
            <SolidColorBrush x:Key="ExpanderHeaderBackground" Color="Transparent"/>
            <SolidColorBrush x:Key="ExpanderHeaderBorderBrush" Color="Transparent"/>
            <SolidColorBrush x:Key="ExpanderContentBackground" Color="Transparent"/>
            <SolidColorBrush x:Key="ExpanderContentBorderBrush" Color="Transparent"/>
          </Expander.Resources>
        </Expander>)xml").as<C::Expander>();
        expander.Padding({0,0,0,0});
        expander.CornerRadius(SettingsCorners);
        expander.HorizontalAlignment(X::HorizontalAlignment::Stretch);
        expander.HorizontalContentAlignment(X::HorizontalAlignment::Stretch);
        return expander;
    }
    void AddSettingsDetails(C::StackPanel const& page,C::StackPanel const& stack){
        auto rule=SettingsRule();rule.Height(1);rule.Margin({46,0,14,0});stack.Children().Append(rule);
        thermalExpander_=SettingsDisclosure();
        thermalExpander_.IsExpanded(false);thermalExpander_.MinHeight(50);
        SettingsId(thermalExpander_,L"ThermalCard");SetName(thermalExpander_,L"温度异常记录");
        C::Grid heading;heading.Margin({-2,0,8,0});heading.ColumnSpacing(12);
        fluent::Column(heading,20);fluent::Column(heading,1,X::GridUnitType::Star);
        fluent::Column(heading,1,X::GridUnitType::Auto);
        fluent::Put(heading,SettingsIcon(SettingGlyph::Thermometer),0,0);
        auto title=DetailText(L"温度异常记录");title.TextWrapping(X::TextWrapping::Wrap);
        title.VerticalAlignment(X::VerticalAlignment::Center);fluent::Put(heading,title,1,0);
        thermalStatus_=DetailText(L"",L"SettingsDetailSecondary");thermalStatus_.VerticalAlignment(X::VerticalAlignment::Center);
        SettingsId(thermalStatus_,L"ThermalStatus");fluent::Put(heading,thermalStatus_,2,0);
        thermalExpander_.Header(heading);
        C::StackPanel history;
        thermalEmpty_=DetailText(L"最多保留最近 5 条高温或核心温差异常记录。",L"SettingsDetailSecondary");
        thermalEmpty_.Margin({16,4,16,12});thermalEmpty_.TextWrapping(X::TextWrapping::Wrap);
        history.Children().Append(thermalEmpty_);
        thermalTable_=C::Grid();thermalTable_.ColumnSpacing(8);thermalTable_.RowSpacing(6);
        thermalTable_.Margin({16,4,16,12});
        fluent::Column(thermalTable_,1.65,X::GridUnitType::Star);fluent::Column(thermalTable_,1,X::GridUnitType::Star);
        fluent::Column(thermalTable_,1,X::GridUnitType::Star);fluent::Column(thermalTable_,1,X::GridUnitType::Auto);
        history.Children().Append(thermalTable_);
        thermalExpander_.Content(history);stack.Children().Append(thermalExpander_);
        std::weak_ptr<int> guard=popupLife_[0].events;
        thermalExpander_.RegisterPropertyChangedCallback(C::Expander::IsExpandedProperty(),
            [this,guard](auto&&,auto&&){if(guard.lock()){
                thermalClosing_=!thermalExpander_.IsExpanded();
                if(!thermalClosing_)RefreshThermalRows(true);
                SettingsContentChanged();
            }});
        thermalExpander_.Collapsed([this,guard](auto&&,auto&&){
            if(guard.lock()){thermalClosing_=false;QueueSettingsFit();}
        });
        RefreshThermalRows();

        auto about=SettingsDisclosure();
        settingsAbout_=about;settingsAboutLabel_=DetailText(L"关于软件");
        auto aboutSurface=SettingsCard(L"AboutCard",8);
        C::Grid header;header.ColumnSpacing(12);header.Margin({-2,0,8,0});
        fluent::Column(header,20);fluent::Column(header,1,X::GridUnitType::Star);
        fluent::Put(header,SettingsIcon(SettingGlyph::Info),0,0);
        settingsAboutLabel_.VerticalAlignment(X::VerticalAlignment::Center);settingsAboutLabel_.TextWrapping(X::TextWrapping::Wrap);
        fluent::Put(header,settingsAboutLabel_,1,0);
        about.Header(header);SetName(about,L"关于软件");SettingsId(about,L"AboutSoftware");
        // Share the icon's bounds across the title, caption and progress track.
        // Keep the bottom inset outside this row, independent of update state.
        constexpr double iconSize=44;
        C::Grid meta;meta.ColumnSpacing(14);meta.Margin({14,12,14,14});
        fluent::Column(meta,iconSize);fluent::Column(meta,1,X::GridUnitType::Star);
        fluent::Column(meta,1,X::GridUnitType::Auto);
        C::Image logo;logo.Width(iconSize);logo.Height(iconSize);logo.Stretch(X::Media::Stretch::Uniform);
        logo.VerticalAlignment(X::VerticalAlignment::Top);SettingsId(logo,L"AboutIcon");
        X::Automation::AutomationProperties::SetAccessibilityView(logo,X::Automation::Peers::AccessibilityView::Raw);
        fluent::Put(meta,logo,0,0);
        C::Grid identity;
        fluent::Row(identity);fluent::Row(identity,X::GridUnitType::Star);
        identity.RowSpacing(creditLift);
        auto name=DetailText(L"Taskbar Monitor",L"SettingsDetailHeading");updateProduct_=name;
        name.FontSize(titleRest);name.Translation({0,titleDrop,0});
        name.TextLineBounds(X::TextLineBounds::TrimToCapHeight);
        name.VerticalAlignment(X::VerticalAlignment::Top);
        SettingsId(name,L"AboutProduct");
        name.TextWrapping(X::TextWrapping::Wrap);name.IsTextSelectionEnabled(true);
        fluent::Put(identity,name,0,0);
        CreateUpdateControls(identity);
        constexpr int textColumn=1;
        fluent::Put(meta,identity,textColumn,0);
        fluent::Put(meta,updateProgress_,textColumn,0);
        fluent::Put(meta,updateCheck_,2,0);
        RefreshUpdateUI();
        C::StackPanel body;
        auto separator=SettingsRule();separator.Height(1);separator.Margin({14,0,14,0});
        body.Children().Append(separator);
        body.Children().Append(meta);
        about.Content(body);aboutSurface.Children().Append(about);
        std::weak_ptr<int> alive=popupLife_[0].events;
        // Native Collapsed fires after its clip animation; observe the state change as
        // well, so the host shrinks in parallel instead of leaving a blank pause.
        about.RegisterPropertyChangedCallback(C::Expander::IsExpandedProperty(),
            [this,alive](auto&&,auto&&){if(alive.lock()){
                settingsAboutClosing_=!settingsAbout_.IsExpanded();SettingsContentChanged();
            }});
        about.Expanding([this,alive,logo](auto&&,auto&&){
            if(!alive.lock())return;
            try{LoadAboutLogo(logo);}catch(const winrt::hresult_error&){++errors_;}
            QueueSettingsFit();
        });
        about.Collapsed([this,alive](auto&&,auto&&){if(alive.lock()){settingsAboutClosing_=false;QueueSettingsFit();}});
    }
    bool MayFitSettings() const noexcept {return settingsNativeTracking_&&settingsGeometry_.Automatic();}
    void SettingsContentChanged(){
        settingsGeometry_.ContentChanged();QueueSettingsFit();
    }
    static LRESULT CALLBACK SettingsWndProc(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR ref) noexcept {
        auto self=reinterpret_cast<Desktop*>(ref);
        if(self&&self->popupLife_[0].hwnd==hwnd){
            try {
                if(message==WM_SIZE)self->OverviewWindowSize(w);
                if(message==WM_ENTERSIZEMOVE||message==WM_SIZING||message==WM_MOVING){
                    // Stop queued and active app geometry *before* Windows applies a drag.
                    // Keep DefSubclassProc in charge of all pointer-driven rectangles.
                    const bool took=self->settingsGeometry_.Enter();
                    if(message==WM_SIZING)self->settingsGeometry_.Size();
                    if(message==WM_MOVING)self->settingsGeometry_.Move();
                    if(took){
                        self->StopSettingsMotion();self->settingsFitQueued_=false;
                        if(self->settingsScroll_)self->settingsScroll_.VerticalScrollBarVisibility(C::ScrollBarVisibility::Auto);
                        self->Trace("settings geometry: native enter\n");
                    }
                    if(self->qa_&&message==WM_SIZING)self->Trace("settings geometry: native size\n");
                    if(self->qa_&&message==WM_MOVING)self->Trace("settings geometry: native move\n");
                }else if(message==WM_EXITSIZEMOVE){
                    self->settingsGeometry_.Exit(); // do not call Fit on release
                    self->Trace("settings geometry: native exit\n");
                }
            }catch(...){++self->errors_;}
        }
        if(message==WM_NCDESTROY)RemoveWindowSubclass(hwnd,SettingsWndProc,id);
        return DefSubclassProc(hwnd,message,w,l);
    }
    void QueueSettingsFit(){
        if(!MayFitSettings()||settingsPreparing_||settingsFitQueued_||!settings_||!settingsPage_||popupLife_[0].closed)return;
        settingsFitQueued_=true;std::weak_ptr<int> guard=popupLife_[0].events;
        const auto epoch=settingsGeometry_.Epoch();
        if(!settings_.DispatcherQueue().TryEnqueue(UI::Dispatching::DispatcherQueuePriority::Low,[this,guard,epoch]{
            if(!guard.lock()||epoch!=settingsGeometry_.Epoch())return;
            settingsFitQueued_=false;if(MayFitSettings())FitSettings(false);
        }))settingsFitQueued_=false;
    }
    void PrepareSettingsMeasure(bool fast){
        // On an unshown Window the native ComboBox includes its not-yet-closed
        // presenter in DesiredSize. Reserve the selected row, not the drop-down.
        // This bound is ONLY for first measurement. Removing it after Loaded
        // leaves normal text scaling, native styles, wrapping and popups untouched.
        constexpr float any=std::numeric_limits<float>::infinity();
        if(!fast)settingsAboutLabel_.Measure({any,any});
        const double glyph=fast?20.0:(std::max)(double(settingsAboutLabel_.DesiredSize().Height),20.0);
        for(auto& c:settingsInputs_)c.MaxHeight((std::max)(42.0,glyph+16.0));
        if(!thermalExpander_.IsExpanded())thermalExpander_.MaxHeight((std::max)(50.0,glyph+20.0));
        if(!settingsAbout_.IsExpanded())settingsAbout_.MaxHeight((std::max)(48.0,glyph+20.0));
    }
    void StopSettingsMotion() noexcept {
        if(settingsResizeTimer_){try{settingsResizeTimer_.Stop();}catch(...){}settingsResizeTimer_=nullptr;}
    }
    void ApplySettingsHeight(HWND hwnd,int height,int y){
        if(!MayFitSettings()||hwnd!=popupLife_[0].hwnd)return;
        RECT r{};if(!GetWindowRect(hwnd,&r))return;
        if(r.bottom-r.top==height&&r.top==y)return;
        SetWindowPos(hwnd,nullptr,r.left,y,r.right-r.left,height,SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER);
    }
    void AnimateSettingsHeight(HWND hwnd,int height,int y){
        if(!MayFitSettings())return;
        RECT r{};if(!GetWindowRect(hwnd,&r))return;
        if(settingsResizeTimer_&&height==settingsGoalHeight_&&y==settingsGoalY_)return;
        if(r.bottom-r.top==height&&r.top==y){StopSettingsMotion();return;}
        settingsStartHeight_=r.bottom-r.top;settingsStartY_=r.top;
        settingsGoalHeight_=height;settingsGoalY_=y;settingsResizeStart_=Clock::now();
        if(!SystemAnimations()||std::abs(settingsStartHeight_-height)<4){StopSettingsMotion();ApplySettingsHeight(hwnd,height,y);return;}
        if(settingsResizeTimer_)return; // New content: continue from actual position; do not stack animations.
        settingsResizeTimer_=settings_.DispatcherQueue().CreateTimer();
        settingsResizeTimer_.Interval(std::chrono::milliseconds(12));
        settingsResizeTimer_.IsRepeating(true);
        std::weak_ptr<int> guard=popupLife_[0].events;
        const auto epoch=settingsGeometry_.Epoch();
        settingsResizeTimer_.Tick([this,guard,hwnd,epoch](auto&&,auto&&){
            if(!guard.lock()||epoch!=settingsGeometry_.Epoch()||!MayFitSettings())return;
            if(IsZoomed(hwnd)||IsIconic(hwnd)){StopSettingsMotion();return;}
            const double elapsed=std::chrono::duration<double,std::milli>(Clock::now()-settingsResizeStart_).count();
            const double t=(std::clamp)(elapsed/152.0,0.0,1.0);
            const double u=t*t*(3.0-2.0*t); // smooth, monotone, no overshoot; only the outer height moves
            const auto h=int(std::lround(settingsStartHeight_+u*(settingsGoalHeight_-settingsStartHeight_)));
            const auto y=int(std::lround(settingsStartY_+u*(settingsGoalY_-settingsStartY_)));
            ApplySettingsHeight(hwnd,h,y);
            if(t>=1.0)StopSettingsMotion();
        });
        settingsResizeTimer_.Start();
    }
    void FitSettings(bool opening){
        if((!opening&&!MayFitSettings())||!settings_||!settingsPage_||popupLife_[0].closed)return;
        HWND hwnd=HostWindow(settings_);
        RECT outer{},client{};MONITORINFO mi{};mi.cbSize=sizeof(mi);
        if(!hwnd||IsZoomed(hwnd)||IsIconic(hwnd)||!GetWindowRect(hwnd,&outer)||!GetClientRect(hwnd,&client)||
           !GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&mi))return;
        UINT dpi=GetDpiForWindow(hwnd);if(!dpi)dpi=96;
        const float scale=float(dpi)/96.f;
        const int pad=MulDiv(8,dpi,96);
        const auto area=mi.rcWork;
        const int wChrome=int(outer.right-outer.left)-int(client.right-client.left);
        const int hChrome=int(outer.bottom-outer.top)-int(client.bottom-client.top);
        int width=outer.right-outer.left; // Once shown, preserve even a user's deliberately narrow width.
        if(opening){
            constexpr float any=std::numeric_limits<float>::infinity();
            settingsPage_.Measure({552.f,any});
            const float preferred=(std::max)(552.f,settingsPage_.DesiredSize().Width); // minimum comfy client; longer text may grow it
            if(std::isfinite(preferred))width=(std::min)(int(area.right-area.left)-2*pad,int(std::ceil(preferred*scale))+wChrome);
        }
        const float bodyWidth=float(width-wChrome)/scale;
        if(bodyWidth<=0)return;
        settingsPage_.Measure({bodyWidth,std::numeric_limits<float>::infinity()});
        double needed=settingsPage_.DesiredSize().Height;if(!std::isfinite(needed)||needed<=0)return;
        const double aboutSize=settingsAbout_.DesiredSize().Height;
        if(!settingsAbout_.IsExpanded()&&!settingsAboutClosing_)settingsHeaderHeight_=aboutSize;
        else if(!settingsAbout_.IsExpanded()&&settingsAboutClosing_&&aboutSize>settingsHeaderHeight_)
            needed-=aboutSize-settingsHeaderHeight_; // the still-animating content is not in the closed target
        const bool userPlaced=!opening&&settingsGeometry_.Placed();
        const int limit=userPlaced?int(area.bottom)-pad-int(outer.top):int(area.bottom-area.top)-2*pad;
        // Let a later fold use the remaining space, not relocate an intentionally moved HWND.
        if(userPlaced&&limit<hChrome+MulDiv(144,dpi,96)){
            if(settingsScroll_)settingsScroll_.VerticalScrollBarVisibility(C::ScrollBarVisibility::Auto);
            return;
        }
        const int available=(std::max)(1,limit);
        const int natural=int(std::ceil(needed*scale))+hChrome;
        const int target=(std::min)(available,natural);
        // An expanding native card temporarily exceeds the intermediate host height.
        // Only show the scroll thumb when the final content actually exceeds the work area.
        const auto bar=!settingsNativeTracking_||natural>available?C::ScrollBarVisibility::Auto:C::ScrollBarVisibility::Hidden;
        if(settingsScroll_&&settingsScroll_.VerticalScrollBarVisibility()!=bar)
            settingsScroll_.VerticalScrollBarVisibility(bar);
        const int unlockedTop=settingsResizeTimer_?settingsGoalY_:int(outer.top);
        const int y=opening ? area.top+(area.bottom-area.top-target)/2 :
            userPlaced?outer.top:(std::clamp)(unlockedTop,int(area.top)+pad,int(area.bottom)-pad-target);
        if(opening){
            SetWindowPos(hwnd,nullptr,area.left+(area.right-area.left-width)/2,y,width,target,
                         SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER);
        }else AnimateSettingsHeight(hwnd,target,y);
    }
