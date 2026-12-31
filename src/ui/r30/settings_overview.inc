    SettingsHistory overviewHistory_;
    struct OverviewItem {
        struct Line {
            X::Shapes::Polyline graph;
            X::Media::PointCollection points;
        };
        C::TextBlock value{nullptr};
        C::Canvas plot{nullptr};
        X::Style style{nullptr};
        C::ToolTip tip{nullptr};
        TrendProjection<winrt::Windows::Foundation::Point> projection;
        std::vector<Line> lines;
        size_t drawn{};
    };
    struct SettingsOverview {
        std::array<OverviewItem,3> items;
        TemperatureText temperature;
        bool minimized{};
    };
    std::unique_ptr<SettingsOverview> overview_;

    void OverviewWindowSize(WPARAM size){
        if(!overview_||popupLife_[0].closed)return;
        const bool minimized=size==SIZE_MINIMIZED;
        if(overview_->minimized==minimized)return;
        overview_->minimized=minimized;
        if(!minimized)DrawOverview(); // No activation or next sampler tick required on restore.
    }
    void DrawPlot(int index){
        if(!overview_||overview_->minimized||popupLife_[0].closed)return;
        auto& tile=overview_->items[index];
        const float width=float(tile.plot.ActualWidth()),height=float(tile.plot.ActualHeight());
        const auto change=tile.projection.Update(overviewHistory_.series[index],width,height);
        if(change.curve){
            // Keep a reusable native line and point collection per uninterrupted run.
            // A single isolated reading has no edge to draw and needs no XAML object.
            size_t used=0;
            tile.projection.Segments([&](auto first,auto end){
                if(used==tile.lines.size()){
                    auto& line=tile.lines.emplace_back();
                    line.graph.Style(tile.style);
                    line.graph.Stretch(X::Media::Stretch::None);
                    line.graph.StrokeThickness(1.8);line.graph.StrokeLineJoin(X::Media::PenLineJoin::Round);
                    line.graph.StrokeStartLineCap(X::Media::PenLineCap::Round);
                    line.graph.StrokeEndLineCap(X::Media::PenLineCap::Round);
                    line.graph.Points(line.points);
                    tile.plot.Children().Append(line.graph);
                }
                auto& line=tile.lines[used];
                line.points.ReplaceAll({first,end});
                if(used>=tile.drawn)line.graph.Visibility(X::Visibility::Visible);
                ++used;
            });
            for(size_t j=used;j<tile.drawn;++j)tile.lines[j].graph.Visibility(X::Visibility::Collapsed);
            tile.drawn=used;
        }
        if(!change.tip)return;
        const int n=tile.projection.visible;
        wchar_t hint[64]{};
        if(n)swprintf(hint,64,L"%d 个有效读数  ·  %.1f 秒",n,tile.projection.tenths/10.);
        tile.tip.Content(box_value(hstring{n?hint:L"等待有效读数"}));
    }
    void DrawOverview(){
        if(!overview_||overview_->minimized||popupLife_[0].closed)return;
        const std::wstring text[]={readout_.cpu.format(false),readout_.ram.format(false),
                                   readout_.temperature(shown_.temperatureView,false)};
        for(int i=0;i<3;++i){
            auto& tile=overview_->items[i];
            if(i==2)overview_->temperature.Set(tile.value,text[i],readout_.temperatureHot(shown_.temperatureView));
            else if(tile.value.Text()!=text[i])tile.value.Text(hstring{text[i]});
            DrawPlot(i);
        }
    }
    void AddOverview(C::StackPanel const& page){
        C::Grid strip;strip.Margin({0,0,0,16});
        SettingsId(strip,L"SettingsOverview");
        constexpr const wchar_t* names[]={L"CPU 使用率",L"内存占用",L"CPU 温度"};
        constexpr const wchar_t* ids[]={L"LiveCpu",L"LiveMemory",L"LiveTemperature"};
        constexpr const wchar_t* styles[]={L"CpuTrend",L"MemoryTrend",L"TemperatureTrend"};
        std::weak_ptr<int> alive=popupLife_[0].events;
        auto view=std::make_unique<SettingsOverview>();
        for(int i=0;i<3;++i){
            if(i){
                fluent::Column(strip,1);
                auto rule=SettingsRule();rule.Margin({0,4,0,4});
                fluent::Put(strip,rule,i*2-1,0);
            }
            fluent::Column(strip,1,X::GridUnitType::Star);
            auto& item=view->items[i];
            C::StackPanel box;box.Background(X::Media::SolidColorBrush(winrt::Windows::UI::Color{0,0,0,0}));box.Padding({12,0,12,0});box.Spacing(2);
            auto caption=DetailText(names[i],L"SettingsDetailSecondary");box.Children().Append(caption);
            item.value=DetailText(i==2?L"00°C":L"00%",L"SettingsReading");SettingsId(item.value,ids[i]);
            item.value.TextWrapping(X::TextWrapping::Wrap);
            X::Automation::AutomationProperties::SetLabeledBy(item.value,caption);
            box.Children().Append(item.value);
            // Canvas reports only its parent's allocation; an old polyline cannot force a minimum width.
            item.plot=C::Canvas();item.plot.Height(36);item.plot.HorizontalAlignment(X::HorizontalAlignment::Stretch);
            item.style=SettingsStyle(styles[i]);
            item.plot.SizeChanged([this,alive,i](auto&&,auto&&){if(alive.lock())DrawPlot(i);});
            X::Automation::AutomationProperties::SetAccessibilityView(item.plot,X::Automation::Peers::AccessibilityView::Raw);
            item.tip=C::ToolTip();C::ToolTipService::SetToolTip(box,item.tip);
            box.Children().Append(item.plot);fluent::Put(strip,box,i*2,0);
        }
        page.Children().Append(strip);
        overview_=std::move(view);DrawOverview();
    }
