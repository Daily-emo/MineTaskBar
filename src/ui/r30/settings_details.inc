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
        constexpr int inset=16+18, collapsedCard=DisclosureGap+2+DisclosureHeight;
        RECT shell{0,0,0,0};
        if(!AdjustWindowRectExForDpi(&shell,WS_OVERLAPPEDWINDOW,FALSE,0,dpi)){warmGeometry_={};return;}
        const int wc=shell.right-shell.left,hc=shell.bottom-shell.top;
        const auto area=mi.rcWork;const int pad=MulDiv(8,dpi,96),desiredWidth=MulDiv(popup_minimum::SettingsWidth,dpi,96)+wc;
        const int w=popup_minimum::SettingsFrameWidth(dpi,wc,area.right-area.left);
        const int h=(std::min)(MulDiv(overview+groups+inset+2*collapsedCard,dpi,96)+hc,int(area.bottom-area.top)-2*pad);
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
    void AddDisclosure(Disclosure& view,C::StackPanel const& card,C::Grid const& labels,
                       C::StackPanel const& body,const wchar_t* id,const wchar_t* title,
                       std::function<void()> prepare){
        view.header=C::Grid{};
        auto const& header=view.header;
        header.MinHeight(DisclosureHeight);
        SettingsId(header,id);
        fluent::Column(header,1,X::GridUnitType::Star);fluent::Column(header,1,X::GridUnitType::Auto);
        // Keep the whole label clickable without any card-sized hover state.
        labels.Background(M::SolidColorBrush(Color{0,0,0,0}));
        labels.Padding({14,0,10,0});
        fluent::Put(header,labels,0,0);
        C::FontIcon chevron;
        chevron.FontFamily(X::Media::FontFamily(L"Segoe Fluent Icons"));
        chevron.Glyph(L"\uE70D");chevron.FontSize(12);
        view.turn=M::RotateTransform{};
        chevron.RenderTransformOrigin({.5f,.5f});chevron.RenderTransform(view.turn);
        view.arrow=C::Button{};
        auto const& arrow=view.arrow;
        auto resources=X::Application::Current().Resources();
        const auto key=box_value(L"SubtleButtonStyle");
        if(resources.HasKey(key))arrow.Style(resources.Lookup(key).as<X::Style>());
        else{
            arrow.Background(M::SolidColorBrush(Color{0,0,0,0}));
            arrow.BorderThickness({0,0,0,0});
        }
        arrow.Content(chevron);arrow.Padding({0,0,0,0});arrow.Margin({0,0,8,0});
        arrow.Width(32);arrow.Height(32);arrow.MinWidth(0);arrow.MinHeight(0);
        arrow.VerticalAlignment(X::VerticalAlignment::Center);
        SettingsId(arrow,std::wstring(id)+L"Arrow");
        SetName(arrow,L"展开"+std::wstring(title));
        fluent::Put(header,arrow,1,0);
        view.drawer=C::Canvas{};view.clip=M::RectangleGeometry{};
        view.body=body;view.drawer.Height(0);view.drawer.Clip(view.clip);
        view.drawer.Visibility(X::Visibility::Collapsed);
        view.drawer.Children().Append(body);
        card.Children().Append(header);card.Children().Append(view.drawer);
        const std::weak_ptr<int> guard=popupLife_[0].events;
        auto* owner=&view;
        view.changed=[this,owner,guard,title,prepare=std::move(prepare)](bool open){
            if(!guard.lock())return;
            SetName(owner->arrow,std::wstring(open?L"收起":L"展开")+title);
            if(open)prepare();
            SettingsContentChanged();
        };
        arrow.Click([guard,owner](auto&&,auto&&){
            if(guard.lock())owner->IsExpanded(!owner->IsExpanded());
        });
        labels.Tapped([guard,owner](auto&&,auto const& args){
            if(guard.lock()){args.Handled(true);owner->IsExpanded(!owner->IsExpanded());}
        });
        auto reflow=[this,owner,guard](auto&&,auto&&){
            if(guard.lock()&&owner->IsExpanded())QueueSettingsFit();
        };
        header.SizeChanged(reflow);
        body.SizeChanged(reflow);
    }
    void AddSettingsDetails(){
        auto thermalSurface=SettingsCard(L"ThermalSurface",DisclosureGap);
        C::Grid heading;heading.ColumnSpacing(12);
        fluent::Column(heading,20);fluent::Column(heading,1,X::GridUnitType::Star);
        fluent::Column(heading,1,X::GridUnitType::Auto);
        fluent::Put(heading,SettingsIcon(SettingGlyph::Thermometer),0,0);
        auto title=DetailText(L"温度异常记录");title.TextWrapping(X::TextWrapping::Wrap);
        title.VerticalAlignment(X::VerticalAlignment::Center);fluent::Put(heading,title,1,0);
        thermalStatus_=DetailText(L"",L"SettingsDetailSecondary");thermalStatus_.VerticalAlignment(X::VerticalAlignment::Center);
        SettingsId(thermalStatus_,L"ThermalStatus");fluent::Put(heading,thermalStatus_,2,0);
        C::StackPanel history;
        thermalEmpty_=DetailText(L"最多保留最近 5 条高温或核心温差异常记录。",L"SettingsDetailSecondary");
        thermalEmpty_.Margin({16,4,16,12});thermalEmpty_.TextWrapping(X::TextWrapping::Wrap);
        history.Children().Append(thermalEmpty_);
        thermalTable_=C::Grid();thermalTable_.ColumnSpacing(8);thermalTable_.RowSpacing(6);
        thermalTable_.Margin({16,4,16,12});
        fluent::Column(thermalTable_,1.65,X::GridUnitType::Star);fluent::Column(thermalTable_,1,X::GridUnitType::Star);
        fluent::Column(thermalTable_,1,X::GridUnitType::Star);fluent::Column(thermalTable_,1,X::GridUnitType::Auto);
        history.Children().Append(thermalTable_);
        AddDisclosure(thermalExpander_,thermalSurface,heading,history,L"ThermalCard",L"温度异常记录",
                      [this]{RefreshThermalRows(true);});
        RefreshThermalRows();

        settingsAboutLabel_=DetailText(L"关于软件");
        auto aboutSurface=SettingsCard(L"AboutCard",DisclosureGap);
        C::Grid header;header.ColumnSpacing(12);
        fluent::Column(header,20);fluent::Column(header,1,X::GridUnitType::Star);
        fluent::Put(header,SettingsIcon(SettingGlyph::Info),0,0);
        settingsAboutLabel_.VerticalAlignment(X::VerticalAlignment::Center);settingsAboutLabel_.TextWrapping(X::TextWrapping::Wrap);
        fluent::Put(header,settingsAboutLabel_,1,0);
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
        AddDisclosure(settingsAbout_,aboutSurface,header,body,L"AboutSoftware",L"关于软件",
                      [this,logo]{try{LoadAboutLogo(logo);}catch(const winrt::hresult_error&){++errors_;}});
    }
    bool MayFitSettings() const noexcept {return settingsGeometry_.Automatic();}
    void SettingsContentChanged(){
        settingsGeometry_.ContentChanged();QueueSettingsFit(true);
    }
    static LRESULT CALLBACK SettingsWndProc(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR ref) noexcept {
        auto self=reinterpret_cast<Desktop*>(ref);
        if(self&&self->popupLife_[0].hwnd==hwnd){
            try {
                if(message==WM_SIZE){
                    self->OverviewWindowSize(w);
                    if(w==SIZE_RESTORED&&!self->settingsResizeTimer_)self->QueueSettingsFit();
                }
                if(message==WM_ENTERSIZEMOVE||message==WM_SIZING||message==WM_MOVING){
                    // Stop queued and active app geometry *before* Windows applies a drag.
                    // Keep DefSubclassProc in charge of all pointer-driven rectangles.
                    const bool took=self->settingsGeometry_.Enter();
                    if(message==WM_SIZING)self->settingsGeometry_.Size(w!=WMSZ_LEFT&&w!=WMSZ_RIGHT);
                    if(took){
                        if(self->settingsResizeTimer_){
                            self->StopSettingsMotion();
                            self->thermalExpander_.Apply(1.);self->settingsAbout_.Apply(1.);
                        }
                        self->settingsAnchorY_.reset();self->settingsFitQueued_=false;
                        if(self->settingsScroll_)self->settingsScroll_.VerticalScrollBarVisibility(C::ScrollBarVisibility::Auto);
                        self->Trace("settings geometry: native enter\n");
                    }
                    if(self->qa_&&message==WM_SIZING)self->Trace("settings geometry: native size\n");
                    if(self->qa_&&message==WM_MOVING)self->Trace("settings geometry: native move\n");
                }else if(message==WM_EXITSIZEMOVE){
                    RECT client{};GetClientRect(hwnd,&client);
                    const auto dpi=GetDpiForWindow(hwnd);
                    self->settingsGeometry_.Exit(double(client.bottom)*96./(dpi?dpi:96));
                    self->QueueSettingsFit();
                    self->Trace("settings geometry: native exit\n");
                }
            }catch(...){++self->errors_;}
        }
        if(message==WM_NCDESTROY)RemoveWindowSubclass(hwnd,SettingsWndProc,id);
        return DefSubclassProc(hwnd,message,w,l);
    }
    void QueueSettingsFit(bool contentChanged=false){
        // Geometry notifications produced by our own timer do not change the
        // destination. Real content changes can still retarget a running fold.
        if(settingsResizeTimer_&&!contentChanged)return;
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
    void ApplySettingsFrame(HWND hwnd,double progress){
        // Apply the reveal and the frame together, even if an oversized
        // user window or the monitor limit makes the HWND height constant.
        thermalExpander_.Apply(progress);
        settingsAbout_.Apply(progress);
        if(IsZoomed(hwnd)||IsIconic(hwnd))return;
        const int h=int(std::lround(settingsStartHeight_+progress*(settingsGoalHeight_-settingsStartHeight_)));
        const int y=int(std::lround(settingsStartY_+progress*(settingsGoalY_-settingsStartY_)));
        ApplySettingsHeight(hwnd,h,y);
    }
    void AnimateSettingsHeight(HWND hwnd,int height,int y,bool retarget){
        if(!MayFitSettings())return;
        RECT r{};if(!GetWindowRect(hwnd,&r))return;
        if(settingsResizeTimer_&&!retarget&&height==settingsGoalHeight_&&y==settingsGoalY_)return;
        const bool drawers=thermalExpander_.shown!=thermalExpander_.goal||settingsAbout_.shown!=settingsAbout_.goal;
        settingsStartHeight_=r.bottom-r.top;settingsStartY_=r.top;
        settingsGoalHeight_=height;settingsGoalY_=y;
        thermalExpander_.Start();settingsAbout_.Start();
        if(!drawers&&settingsStartHeight_==height&&settingsStartY_==y){
            StopSettingsMotion();
            if(retarget)ApplySettingsFrame(hwnd,1.);
            return;
        }
        if(!SystemAnimations()||(!drawers&&std::abs(settingsStartHeight_-height)<4)){
            StopSettingsMotion();ApplySettingsFrame(hwnd,1.);return;
        }
        settingsResizeStart_=Clock::now();
        if(settingsResizeTimer_)return; // Reverse in place, using the actual current heights.
        settingsResizeTimer_=settings_.DispatcherQueue().CreateTimer();
        settingsResizeTimer_.Interval(std::chrono::milliseconds(12));
        settingsResizeTimer_.IsRepeating(true);
        std::weak_ptr<int> guard=popupLife_[0].events;
        const auto epoch=settingsGeometry_.Epoch();
        settingsResizeTimer_.Tick([this,guard,hwnd,epoch](auto const& timer,auto&&){
            if(!guard.lock()||timer!=settingsResizeTimer_||epoch!=settingsGeometry_.Epoch()||!MayFitSettings())return;
            const double elapsed=std::chrono::duration<double,std::milli>(Clock::now()-settingsResizeStart_).count();
            const double t=IsIconic(hwnd)?1.:(std::clamp)(elapsed/190.0,0.,1.);
            ApplySettingsFrame(hwnd,t*t*(3.-2.*t));
            if(t>=1.){StopSettingsMotion();QueueSettingsFit();}
        });
        settingsResizeTimer_.Start();
    }
    void FitSettings(bool opening){
        if((!opening&&!MayFitSettings())||!settings_||!settingsPage_||popupLife_[0].closed)return;
        HWND hwnd=HostWindow(settings_);
        RECT outer{},client{};MONITORINFO mi{};mi.cbSize=sizeof(mi);
        if(!hwnd||IsIconic(hwnd)||!GetWindowRect(hwnd,&outer)||!GetClientRect(hwnd,&client)||
           !GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&mi))return;
        UINT dpi=GetDpiForWindow(hwnd);if(!dpi)dpi=96;
        const float scale=float(dpi)/96.f;
        const auto area=mi.rcWork;
        const int wChrome=int(outer.right-outer.left-client.right);
        const int hChrome=int(outer.bottom-outer.top-client.bottom);
        const int areaW=area.right-area.left,areaH=area.bottom-area.top;
        const int width=opening?popup_minimum::SettingsFrameWidth(dpi,wChrome,areaW):
                                 int(outer.right-outer.left);
        const float bodyWidth=(std::max)(float(popup_minimum::SettingsWidth),float(width-wChrome)/scale);
        bool changed=thermalExpander_.Measure();
        changed=settingsAbout_.Measure()||changed;
        settingsPage_.Measure({bodyWidth,std::numeric_limits<float>::infinity()});
        // DesiredSize includes only the visible part of each drawer. Substitute
        // the targets once, instead of following an intermediate animated size.
        const double needed=settingsPage_.DesiredSize().Height+
            (thermalExpander_.goal-thermalExpander_.shown)+(settingsAbout_.goal-settingsAbout_.shown);
        if(!std::isfinite(needed)||needed<=0||areaH<=0)return;
        const int minimum=MulDiv(popup_minimum::SettingsHeight,dpi,96)+hChrome;
        const int natural=(std::max)(minimum,int(std::ceil(needed*scale))+hChrome);
        const int preferred=(std::max)(natural,int(std::lround(settingsGeometry_.HeightFloor()*scale))+hChrome);
        const int target=(std::min)(areaH,preferred);
        const int pad=(std::min)(MulDiv(8,dpi,96),(areaH-target)/2);
        const bool overflow=IsZoomed(hwnd)?needed*scale>client.bottom:natural>areaH;
        const auto bar=overflow?C::ScrollBarVisibility::Auto:C::ScrollBarVisibility::Hidden;
        if(settingsScroll_&&settingsScroll_.VerticalScrollBarVisibility()!=bar)
            settingsScroll_.VerticalScrollBarVisibility(bar);
        // Keep a user-placed window anchored. If expansion moved it up to
        // clear the taskbar, return toward that anchor on the way back down.
        const bool expanded=thermalExpander_.IsExpanded()||settingsAbout_.IsExpanded();
        if(!opening&&expanded&&!settingsAnchorY_)settingsAnchorY_=int(outer.top);
        const int top=settingsAnchorY_.value_or(settingsResizeTimer_?settingsGoalY_:int(outer.top));
        if(!expanded&&!settingsResizeTimer_&&outer.bottom-outer.top==target)settingsAnchorY_.reset();
        const int y=opening?area.top+(areaH-target)/2:
            (std::clamp)(top,int(area.top)+pad,int(area.bottom)-pad-target);
        if(opening){
            SetWindowPos(hwnd,nullptr,area.left+(areaW-width)/2,y,width,target,
                         SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER);
        }else AnimateSettingsHeight(hwnd,target,y,changed);
    }
