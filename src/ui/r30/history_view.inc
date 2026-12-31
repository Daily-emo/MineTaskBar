// History window and asynchronous projection, included by Desktop.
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
    using Days=std::map<int,Traffic>;
    using Index=winrt::Windows::Foundation::IInspectable;
    struct Projection {
        std::shared_ptr<const Days> days;
        std::vector<HistoryRow> rows;
        std::vector<Index> indexes;
        history_scale::Scale scale;
        std::wstring summary;
        int period{};
        bool partial{};
    };
    std::shared_ptr<const Days> historySnapshot_;
    std::future<Projection> historyJob_;
    bool historyPartial_{};
    const Days& HistoryDays()const noexcept{
        return historySnapshot_?*historySnapshot_:state_.traffic;
    }
    static Projection BuildProjection(std::shared_ptr<const Days> days,int period,bool partial){
        Projection result;
        result.days=std::move(days);result.period=period;result.partial=partial;
        Days groups;
        if(period)for(auto const& [day,delta]:*result.days)AddTraffic(groups[Group(day,period)],delta);
        auto const& grouped=period?groups:*result.days;
        auto& rows=result.rows;
        std::vector<Bytes> totals;
        rows.reserve(grouped.size());totals.reserve(grouped.size());
        Bytes combined{};
        for(auto i=grouped.rbegin();i!=grouped.rend();++i){
            const auto& [day,d]=*i;
            const Bytes sum=Total(d);
            totals.push_back(sum);combined+=sum;
            rows.push_back({{HistoryDate(day,period),DirectionAmount(d.upload,d.undirected),
                             DirectionAmount(d.download,d.undirected),Amount(sum)},sum,false,history_calendar::Band(sum)});
        }
        result.scale=history_scale::Scale(std::move(totals));
        if(rows.empty()){
            rows.push_back({{partial?L"正在读取流量记录…":L"暂时没有流量记录",L"",L"",L""},0,true});
        }else{
            result.summary=(partial?L"暂存 ":L"共 ")+std::to_wstring(rows.size())+L" 条记录　·　合计 "+Amount(combined);
        }
        // Box only agile integer values on the worker. XAML controls and the
        // observable collection itself are created exclusively by the UI thread.
        result.indexes.reserve(rows.size());
        for(uint32_t i=0;i<rows.size();++i)result.indexes.push_back(box_value(i));
        return result;
    }
    double HistoryFraction(const HistoryRow& row)const noexcept{
        return historyScale_.fraction(row.total,history_scale::Mode(sizeMode_));
    }
    void SetHistoryBar(C::Grid const& chart,HistoryRow const& row){
        const double fraction=HistoryFraction(row);
        chart.Visibility(row.empty?X::Visibility::Collapsed:X::Visibility::Visible);
        auto first=chart.ColumnDefinitions().GetAt(0);
        first.MinWidth(fraction>0&&sizeMode_==int(history_scale::Mode::Balanced)?2.:0.);
        first.Width({fraction,X::GridUnitType::Star});
        chart.ColumnDefinitions().GetAt(1).Width({1.-fraction,X::GridUnitType::Star});
        auto fill=chart.Children().GetAt(0).as<C::Border>();
        fill.Visibility(fraction>0?X::Visibility::Visible:X::Visibility::Collapsed);
    }
    void RescaleHistory(){
        // Keep the collection, realized containers and scroll position intact.
        auto panel=historyList_.ItemsPanelRoot().try_as<C::ItemsStackPanel>();
        if(!panel)return;
        const int first=(std::max)(0,panel.FirstCacheIndex());
        const int last=(std::min)(int(historyRows_.size())-1,panel.LastCacheIndex());
        for(int index=first;index<=last;++index){
            auto item=historyList_.ContainerFromIndex(index).try_as<C::ListViewItem>();
            if(!item)continue;
            if(auto root=item.ContentTemplateRoot().try_as<C::Grid>())
                SetHistoryBar(root.Children().GetAt(4).as<C::Grid>(),historyRows_[index]);
        }
    }
    void ReleaseHistoryView(){
        historyJob_={};historySnapshot_.reset();historyPartial_=false;
        historyList_=nullptr;historySummary_=nullptr;ResetCalendar();historyRows_.clear();
        displayedHistoryPeriod_=displayedHistoryScale_=-1;
    }
    void RequestHistory(){
        if(!historyList_||popupLife_[1].closed||historyJob_.valid())return;
        if(period_==displayedHistoryPeriod_){
            if(sizeMode_!=displayedHistoryScale_){
                RescaleHistory();
                displayedHistoryScale_=sizeMode_;
            }
            return;
        }
        auto days=historySnapshot_;
        bool ready=!historyPartial_;
        std::function<tb::Rows()> capture;
        if(!sampler_){
            if(!days||displayedHistoryPeriod_<0)days=std::make_shared<const Days>(state_.traffic);
        }else if(!days){
            capture=sampler_->captureHistory(&ready);
        }
        historySummary_.Text(L"正在读取流量记录…");
        historyList_.Visibility(X::Visibility::Collapsed);
        historyJob_=DispatchBackground(wake_,[days=std::move(days),capture=std::move(capture),
                                               period=period_,partial=!ready]()mutable{
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            struct Apartment {~Apartment(){winrt::uninit_apartment();}} scope;
            if(!days){
                auto snapshot=std::make_shared<Days>();
                for(auto const& [date,n]:capture())
                    snapshot->emplace_hint(snapshot->end(),int(date),Traffic{n.up,n.down,0});
                days=std::move(snapshot);
            }
            return BuildProjection(std::move(days),period,partial);
        });
    }
    void ProgressHistory(){
        using namespace std::chrono_literals;
        if(!historyList_||popupLife_[1].closed)return;
        if(historyJob_.valid()){
            if(historyJob_.wait_for(0ms)!=std::future_status::ready)return;
            Projection ready;
            try{ready=historyJob_.get();}
            catch(...){historySummary_.Text(L"读取失败，请重新打开历史流量窗口。");return;}
            const bool newData=historySnapshot_!=ready.days;
            historySnapshot_=std::move(ready.days);historyPartial_=ready.partial;
            if(newData&&monthTotal_){calendarToday_=0;RefreshCalendar();}
            // A burst of selector changes has one worker and one latest request.
            if(period_!=ready.period){
                displayedHistoryPeriod_=-1;
                RequestHistory();return;
            }
            auto indexes=winrt::single_threaded_observable_vector<Index>(std::move(ready.indexes));
            historyRows_=std::move(ready.rows);historyScale_=std::move(ready.scale);
            historySummary_.Text(hstring{ready.summary});historyContainers_=0;
            historyList_.ItemsSource(indexes);
            historyList_.Visibility(X::Visibility::Visible);
            displayedHistoryPeriod_=period_;displayedHistoryScale_=sizeMode_;
        }
        // The first disk load may have been busy when the window opened.
        // Upgrade a provisional snapshot once; never rebuild for each frame.
        if(historyPartial_&&sampler_&&sampler_->historyReady()){
            historySnapshot_.reset();historyPartial_=false;
            displayedHistoryPeriod_=-1;
            RequestHistory();
        }
    }
    void BindHistoryList(){
        historyList_.ItemTemplate(X::Markup::XamlReader::Load(LR"xml(
<DataTemplate xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation">
  <Grid MinHeight="37" Padding="9,0,31,0">
    <Grid.ColumnDefinitions>
      <ColumnDefinition Width="100"/><ColumnDefinition Width="76"/><ColumnDefinition Width="84"/><ColumnDefinition Width="86"/><ColumnDefinition Width="*"/>
    </Grid.ColumnDefinitions>
    <TextBlock VerticalAlignment="Center" TextTrimming="CharacterEllipsis"/>
    <TextBlock Grid.Column="1" TextAlignment="Right" VerticalAlignment="Center" Foreground="{ThemeResource TextFillColorSecondaryBrush}"/>
    <TextBlock Grid.Column="2" TextAlignment="Right" VerticalAlignment="Center" Foreground="{ThemeResource TextFillColorSecondaryBrush}"/>
    <TextBlock Grid.Column="3" TextAlignment="Right" VerticalAlignment="Center" FontWeight="SemiBold"/>
    <Grid Grid.Column="4" Margin="14,0,0,0" Height="8" VerticalAlignment="Center"
          Background="{ThemeResource DividerStrokeColorDefaultBrush}" CornerRadius="4"
          AutomationProperties.Name="该时段的总流量">
      <Grid.ColumnDefinitions><ColumnDefinition Width="*"/><ColumnDefinition Width="*"/></Grid.ColumnDefinitions>
      <Border Grid.Column="0" CornerRadius="4"/>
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
            SetHistoryBar(chart,row);
            chart.Children().GetAt(0).as<C::Border>().Background(CalendarBrush(calendarColors_[row.band]));
            args.Handled(true);
            if(qa_ && (++historyContainers_==1||historyContainers_%100==0)){
                char msg[96];snprintf(msg,sizeof msg,"history WinUI row realized #%u",historyContainers_);TraceTime(msg);
            }
        });
    }

    C::Grid HistoryHeadings(){
        C::Grid layout;
        layout.Padding({9,0,9,0});
        layout.MinHeight(34);
        fluent::Column(layout,100);fluent::Column(layout,76);fluent::Column(layout,84);fluent::Column(layout,86);
        fluent::Column(layout,1,X::GridUnitType::Star);
        const wchar_t* values[]={L"日期",L"上传",L"下载",L"总流量",L"图表"};
        for(int i=0;i<5;i++){
            auto text=fluent::Label(values[i],L"BodyStrongTextBlockStyle");
            text.VerticalAlignment(X::VerticalAlignment::Center);
            if(i>0&&i<4)text.TextAlignment(X::TextAlignment::Right);
            if(i==4)text.Margin({14,0,0,0});
            fluent::Put(layout,text,i,0);
        }
        return layout;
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

    static auto CalendarColor(uint32_t rgb){
        return winrt::Microsoft::UI::ColorHelper::FromArgb(255,uint8_t(rgb>>16),uint8_t(rgb>>8),uint8_t(rgb));
    }
    static X::Media::SolidColorBrush CalendarBrush(uint32_t rgb){
        return X::Media::SolidColorBrush(CalendarColor(rgb));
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
    void ResetCalendar(){
        for(auto& cell:calendarCells_)cell=CalendarCell{};
        calYear_=nullptr;calMonth_=nullptr;calPrev_=nullptr;calNext_=nullptr;monthTotal_=nullptr;
        calendarMinYear_=calendarMaxYear_=calendarToday_=0;
    }
    void RefreshCalendar(int requested=0){
        if(!monthTotal_||changingCalendar_)return;
        changingCalendar_=true;
        const int today=Today();
        const auto& days=HistoryDays();
        const int minYear=days.empty()?today/10000:std::min(today/10000,days.begin()->first/10000);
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
            auto at=days.find(day);
            const auto d=at!=days.end()?at->second:Traffic{};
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
        // Share brushes across cells. A theme change only updates the palette.
        X::Media::SolidColorBrush surface,ink,weekendInk,workA,workB,restA,restB,todayWork,todayRest;
        auto paint=[=](X::ElementTheme theme){
            const bool dark=theme==X::ElementTheme::Dark;
            surface.Color(CalendarColor(dark?0x2b2b2b:0xffffff));
            ink.Color(CalendarColor(dark?0xd1e7ff:0x00396b));
            weekendInk.Color(CalendarColor(dark?0xffd7d4:0x831d1c));
            workA.Color(CalendarColor(dark?0x203449:0xe5f2fd));
            workB.Color(CalendarColor(dark?0x243c52:0xeff7fe));
            restA.Color(CalendarColor(dark?0x422f35:0xfbecec));
            restB.Color(CalendarColor(dark?0x4a343a:0xfdf4f4));
            todayWork.Color(CalendarColor(dark?0x72c5ff:0x0185ee));
            todayRest.Color(CalendarColor(dark?0xff9a91:0xda5b5b));
        };
        paint(card.ActualTheme());
        card.ActualThemeChanged([paint](X::FrameworkElement const& sender,auto&&){paint(sender.ActualTheme());});
        card.Background(surface);card.CornerRadius({8,8,8,8});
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
            cell.plate=C::Border{};cell.plate.Background(weekend?(odd?restA:restB):(odd?workA:workB));
            cell.plate.BorderBrush(weekend?todayRest:todayWork);
            cell.number=fluent::Label(L"",L"CaptionTextBlockStyle");cell.number.FontSize(15);cell.number.Foreground(weekend?weekendInk:ink);
            cell.number.HorizontalAlignment(X::HorizontalAlignment::Center);
            cell.mark=C::Border{};cell.mark.Width(12);cell.mark.Height(12);cell.mark.CornerRadius({3,3,3,3});
            cell.mark.HorizontalAlignment(X::HorizontalAlignment::Center);cell.mark.Visibility(X::Visibility::Collapsed);
            C::StackPanel lines;lines.VerticalAlignment(X::VerticalAlignment::Center);lines.Spacing(2);lines.Children().Append(cell.number);lines.Children().Append(cell.mark);
            cell.plate.Child(lines);fluent::Put(month,cell.plate,col,row);
        }
        fluent::Put(card,month,0,0);
        C::StackPanel legend;legend.Spacing(7);legend.Margin({0,8,0,0});
        auto caption=fluent::Label(L"图例",L"CaptionTextBlockStyle");caption.Foreground(ink);legend.Children().Append(caption);
        const wchar_t* ranges[]={L"0–1 GB",L"1–10 GB",L"10–100 GB",L"100 GB–1 TB",L"1 TB 以上"};
        for(unsigned i=0;i<5;++i){
            C::StackPanel line;line.Orientation(C::Orientation::Horizontal);line.Spacing(5);
            C::Border dot;dot.Width(11);dot.Height(11);dot.CornerRadius({3,3,3,3});dot.VerticalAlignment(X::VerticalAlignment::Center);dot.Background(CalendarBrush(calendarColors_[i]));
            auto label=fluent::Label(ranges[i],L"CaptionTextBlockStyle");label.Foreground(ink);
            line.Children().Append(dot);line.Children().Append(label);legend.Children().Append(line);
        }
        fluent::Put(card,legend,1,0);
        monthTotal_=fluent::Label(L"",L"CaptionTextBlockStyle");monthTotal_.Foreground(ink);monthTotal_.FontSize(14);monthTotal_.TextWrapping(X::TextWrapping::Wrap);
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
            period_=0;sizeMode_=defaultScale_;historyCalendar_=false;
            displayedHistoryPeriod_=displayedHistoryScale_=-1;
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
            C::ComboBox period;period.MinWidth(105);period.Margin({0,0,12,0});SetName(period,L"统计方式");
            for(auto s:{L"日视图",L"周视图",L"月视图",L"季度视图",L"年视图"})period.Items().Append(box_value(s));
            period.SelectedIndex(period_);
            std::weak_ptr<int> guard=popupLife_[1].events;
            // Apply committed selections directly. Closing a flyout is not a data change.
            period.SelectionChanged([this,guard](auto const& sender,auto&&){
                auto period=sender.template as<C::ComboBox>();
                if(guard.lock()&&period.SelectedIndex()>=0){period_=period.SelectedIndex();RequestHistory();}
            });
            filters.Children().Append(period);
            label(L"图表显示比例：");
            C::ComboBox mode;mode.MinWidth(111);SetName(mode,L"图表显示比例");
            mode.Items().Append(box_value(L"线性比例"));mode.Items().Append(box_value(L"对数比例"));
            mode.Items().Append(box_value(L"均衡比例"));
            auto explain=[](C::ComboBox const& box){
                const wchar_t* tips[]={L"条长与总流量成正比，最长的一条代表本组峰值。",
                                       L"按字节数取对数，突出小流量，压缩大流量之间的差距。",
                                       L"根据本组流量分布调整条长，让小流量看得清，大流量也能分出差距。"};
                C::ToolTipService::SetToolTip(box,box_value(hstring{tips[box.SelectedIndex()]}));
            };
            mode.SelectedIndex(sizeMode_);explain(mode);
            mode.SelectionChanged([this,guard,explain](auto const& sender,auto&&){
                auto mode=sender.template as<C::ComboBox>();
                if(!guard.lock()||mode.SelectedIndex()<0)return;
                sizeMode_=mode.SelectedIndex();explain(mode);
                RequestHistory();
            });
            filters.Children().Append(mode);fluent::Put(content,filters,0,0);
            auto headings=HistoryHeadings();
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
            C::ScrollViewer calendarPage;calendarPage.VerticalScrollBarVisibility(C::ScrollBarVisibility::Auto);calendarPage.HorizontalScrollMode(C::ScrollMode::Disabled);calendarPage.HorizontalContentAlignment(X::HorizontalAlignment::Stretch);calendarPage.Margin({0,0,22,0});calendarPage.Visibility(historyCalendar_?X::Visibility::Visible:X::Visibility::Collapsed);
            if(historyCalendar_)content.Visibility(X::Visibility::Collapsed);
            fluent::Put(page,calendarPage,0,1);
            tabs.SelectionChanged([this,list,calendar,content,calendarPage,guard](C::SelectorBar const& sender,auto&&){
                if(!guard.lock())return;
                const auto current=sender.SelectedItem();
                historySummary_.Visibility(current==calendar?X::Visibility::Collapsed:X::Visibility::Visible);
                if(current==calendar){
                    historyCalendar_=true;
                    if(!calendarPage.Content())calendarPage.Content(CalendarPage());
                    else RefreshCalendar();
                    SwitchHistoryPage(calendarPage,content);
                }
                else if(current==list){historyCalendar_=false;SwitchHistoryPage(content,calendarPage);}
            });
            C::Grid footer;footer.Margin({0,0,22,0});fluent::Column(footer,1,X::GridUnitType::Star);fluent::Column(footer,1,X::GridUnitType::Auto);
            historySummary_=fluent::Label(L"",L"CaptionTextBlockStyle");
            historySummary_.VerticalAlignment(X::VerticalAlignment::Center);
            historySummary_.Opacity(0.75);
            fluent::Put(footer,historySummary_,0,0);
            auto done=Action(L"确定");done.MinWidth(76);
            done.Click([this,guard](auto&&,auto&&){if(guard.lock())CloseDesktopWindow(1);});
            fluent::Put(footer,done,1,0);fluent::Put(page,footer,0,2);
            RequestHistory();
            C::ScrollViewer narrow; narrow.HorizontalScrollMode(C::ScrollMode::Disabled);
            narrow.HorizontalScrollBarVisibility(C::ScrollBarVisibility::Disabled);
            narrow.VerticalScrollMode(C::ScrollMode::Disabled);narrow.VerticalScrollBarVisibility(C::ScrollBarVisibility::Disabled);
            narrow.HorizontalContentAlignment(X::HorizontalAlignment::Stretch);narrow.VerticalContentAlignment(X::VerticalAlignment::Stretch);
            narrow.Content(page);AllowNarrowViewport(narrow,page,popup_minimum::HistoryWidth);
            SetPopupContent(history_,narrow,guard);
        }
        OpenDesktopWindow(history_);
    }
