// Included inside Desktop. The button and the status belong to the product
// row. The Expander header stays a plain disclosure control.
    static constexpr float creditLift=6.f,titleDrop=3.f;
    static constexpr double titleRest=18,titleBusy=16;
    C::TextBlock updateProduct_{nullptr};
    C::Grid updateCaption_{nullptr};
    C::TextBlock updateCredits_{nullptr},updateOutgoing_{nullptr};
    C::Button updateCheck_{nullptr};
    C::ProgressBar updateProgress_{nullptr};
    UI::Dispatching::DispatcherQueueTimer creditTimer_{nullptr};
    std::optional<tb::update::Phase> updateShown_;
    static std::wstring AboutVersion(){
        return L"版本 "+tb::update::currentVersion()+L"   ·   作者 Farewell";
    }
    void StopCreditTimer() noexcept {
        if(!creditTimer_)return;
        try{creditTimer_.Stop();}catch(...){}
        creditTimer_=nullptr;
    }
    void ResetUpdateUI() noexcept {
        StopCreditTimer();
        updateShown_.reset();
        updateCheck_=nullptr;updateProgress_=nullptr;
        updateProduct_=nullptr;updateCaption_=nullptr;updateCredits_=nullptr;updateOutgoing_=nullptr;
    }
    // Move the caption as a unit. Text replacement animates only its children.
    // A progress tick or a change between busy phases never restarts the lift.
    void PositionUpdateIdentity(bool active){
        const bool wasActive=updateShown_&&tb::update::busy(*updateShown_);
        if(active==wasActive)return;
        const float target=active?-creditLift:0.f;
        const float titleY=active?0.f:titleDrop;
        const double font=active?titleBusy:titleRest;
        const float startScale=float(updateProduct_.FontSize()/font);
        // Reflow the final font once. Animate from the former size at the
        // top-left origin, then render the real target font at unit scale.
        updateProduct_.FontSize(font);
        if(updateShown_&&updateCaption_.IsLoaded()&&settingsAbout_.IsExpanded()&&SystemAnimations()){
            try{
                using namespace std::chrono_literals;
                auto compositor=H::ElementCompositionPreview::GetElementVisual(updateCaption_).Compositor();
                auto ease=compositor.CreateCubicBezierEasingFunction({.20f,.68f},{.26f,1.f});
                auto move=compositor.CreateVector3KeyFrameAnimation();
                move.Target(L"Translation");move.Duration(190ms);
                move.InsertKeyFrame(1.f,{0,target,0},ease);
                updateCaption_.StartAnimation(move);
                auto shift=compositor.CreateVector3KeyFrameAnimation();
                shift.Target(L"Translation");shift.Duration(190ms);
                shift.InsertKeyFrame(1.f,{0,titleY,0},ease);
                auto scale=compositor.CreateVector3KeyFrameAnimation();
                scale.Target(L"Scale");scale.Duration(190ms);
                scale.InsertKeyFrame(0.f,{startScale,startScale,1});
                scale.InsertKeyFrame(1.f,{1,1,1},ease);
                updateProduct_.StartAnimation(shift);
                updateProduct_.StartAnimation(scale);
                if(active){
                    auto fade=compositor.CreateScalarKeyFrameAnimation();
                    fade.Target(L"Opacity");fade.Duration(190ms);
                    fade.InsertKeyFrame(0.f,0.f);fade.InsertKeyFrame(.36f,0.f);fade.InsertKeyFrame(1.f,1.f,ease);
                    updateProgress_.StartAnimation(fade);
                }
                return;
            }catch(...){updateProgress_.Opacity(1);}
        }
        updateProduct_.Translation({0,titleY,0});
        updateProduct_.Scale({1,1,1});
        updateCaption_.Translation({0,target,0});
    }
    // Two labels occupy the same line. The compositor slides the previous
    // value out before revealing the new one, without changing window height.
    void ReplaceUpdateText(std::wstring_view value,bool animate){
        const hstring next{value};
        if(updateCredits_.Text()==next)return;
        const auto previous=updateCredits_.Text();
        updateCredits_.Text(next);
        if(!animate||!updateCredits_.IsLoaded()||!settingsAbout_.IsExpanded()||!SystemAnimations())return;
        try{
            using namespace std::chrono_literals;
            auto compositor=H::ElementCompositionPreview::GetElementVisual(updateCredits_).Compositor();
            auto ease=compositor.CreateCubicBezierEasingFunction({0.18f,0.70f},{0.24f,1.f});
            auto transition=[&](C::TextBlock const& label,bool incoming){
                auto fade=compositor.CreateScalarKeyFrameAnimation();
                fade.Target(L"Opacity");fade.Duration(245ms);
                auto move=compositor.CreateVector3KeyFrameAnimation();
                move.Target(L"Translation");move.Duration(245ms);
                if(incoming){
                    fade.InsertKeyFrame(0,0);fade.InsertKeyFrame(.36f,0);fade.InsertKeyFrame(1,1,ease);
                    move.InsertKeyFrame(0,{0,6,0});move.InsertKeyFrame(.32f,{0,6,0});move.InsertKeyFrame(1,{0,0,0},ease);
                }else{
                    fade.InsertKeyFrame(0,1);fade.InsertKeyFrame(.40f,0);fade.InsertKeyFrame(1,0);
                    move.InsertKeyFrame(0,{0,0,0});move.InsertKeyFrame(.50f,{0,-5,0});move.InsertKeyFrame(1,{0,-5,0});
                }
                label.StartAnimation(fade);label.StartAnimation(move);
            };
            updateOutgoing_.Text(previous);
            transition(updateOutgoing_,false);
            transition(updateCredits_,true);
        }catch(...){
            updateOutgoing_.Text(L"");updateOutgoing_.Opacity(0);
            updateCredits_.Opacity(1);updateCredits_.Translation({0,0,0});
        }
    }
    void RestoreCreditsLater(){
        using namespace std::chrono_literals;
        creditTimer_=settings_.DispatcherQueue().CreateTimer();
        creditTimer_.Interval(3s);creditTimer_.IsRepeating(false);
        std::weak_ptr<int> alive=popupLife_[0].events;
        creditTimer_.Tick([this,alive](auto const& sender,auto&&){
            if(!alive.lock()||sender!=creditTimer_)return;
            creditTimer_=nullptr;
            if(updateShown_==tb::update::Phase::Current)ReplaceUpdateText(AboutVersion(),true);
        });
        creditTimer_.Start();
    }
    void RefreshUpdateUI(){
        if(!updateCheck_||popupLife_[0].closed)return;
        using Phase=tb::update::Phase;
        const auto phase=updater_.phase();
        const bool changed=updateShown_!=phase;
        const bool fetching=phase==Phase::Downloading;
        if(!changed&&!fetching)return;
        const bool active=tb::update::busy(phase);
        const int progress=std::clamp(updater_.percent(),0,100);
        if(fetching)updateProgress_.Value(progress);
        if(changed){
            StopCreditTimer();
            updateCheck_.IsEnabled(!active);
            updateCheck_.Content(box_value(phase==Phase::Failed?L"重试":phase==Phase::Checking?L"检查中…":
                                           active?L"更新中…":L"检查更新"));
            updateProgress_.IsIndeterminate(active&&!fetching);
            updateProgress_.Visibility(active?X::Visibility::Visible:X::Visibility::Collapsed);
            PositionUpdateIdentity(active);
        }
        std::wstring status;
        switch(phase){
        case Phase::Checking:case Phase::Idle:status=AboutVersion();break;
        case Phase::Current:
            // Opening a new window after a previous check should show its version.
            status=updateShown_?L"已是最新版本":AboutVersion();
            if(updateShown_)RestoreCreditsLater();
            break;
        case Phase::Downloading:status=L"正在下载更新  "+std::to_wstring(progress)+L"%";break;
        case Phase::Verifying:status=L"正在验证更新…";break;
        case Phase::Installing:status=L"正在安装，即将重启…";break;
        case Phase::Failed:
            status=updater_.message();
            if(status.empty())status=L"更新未完成，请重试";
            break;
        }
        if(changed)C::ToolTipService::SetToolTip(updateCredits_,phase==Phase::Failed?box_value(hstring{status}):nullptr);
        ReplaceUpdateText(status,changed);
        updateShown_=phase;
    }
    void CreateUpdateControls(C::Grid const& identity){
        updateCaption_=C::Grid{};
        updateCaption_.VerticalAlignment(X::VerticalAlignment::Bottom);
        updateCredits_=DetailText(AboutVersion());
        SettingsId(updateCredits_,L"AboutCredits");
        updateCredits_.IsTextSelectionEnabled(true);
        updateOutgoing_=DetailText(L"");
        updateOutgoing_.Opacity(0);updateOutgoing_.IsHitTestVisible(false);
        X::Automation::AutomationProperties::SetAccessibilityView(updateOutgoing_,X::Automation::Peers::AccessibilityView::Raw);
        for(auto const& text:{updateOutgoing_,updateCredits_}){
            text.TextTrimming(X::TextTrimming::CharacterEllipsis);
            updateCaption_.Children().Append(text);
        }
        fluent::Put(identity,updateCaption_,0,1);
        updateCheck_=Action(L"检查更新");updateCheck_.MinWidth(98);
        updateCheck_.HorizontalAlignment(X::HorizontalAlignment::Right);
        updateCheck_.VerticalAlignment(X::VerticalAlignment::Center);
        SettingsId(updateCheck_,L"CheckUpdate");
        C::ToolTipService::SetToolTip(updateCheck_,box_value(L"发现新版后将直接下载、校验并重启程序"));
        updateProgress_=C::ProgressBar{};updateProgress_.Minimum(0);updateProgress_.Maximum(100);
        updateProgress_.Height(3);
        updateProgress_.VerticalAlignment(X::VerticalAlignment::Bottom);
        SettingsId(updateProgress_,L"UpdateProgress");SetName(updateProgress_,L"软件更新进度");
#ifndef MINE_HISTORY_PREVIEW
        std::weak_ptr<int> alive=popupLife_[0].events;
        updateCheck_.Click([this,alive](auto&&,auto&&){
            if(alive.lock()&&updateCheck_.IsEnabled())CheckUpdate();
        });
#endif
    }
