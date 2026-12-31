// Included inside Desktop. This settings card queries Task Scheduler in the background.
// A changing registration is serialized: the next settings window observes
// the result of a pending write before allowing another selection.
    struct StartupResult {
        startup_cleanup::View view{};
        std::wstring error;
    };
    std::future<StartupResult> startupWork_;
    C::ComboBox startupChoice_{nullptr};
    C::TextBlock startupNote_{nullptr};
    startup_cleanup::View startupView_{};
    bool startupBinding_{},startupWriting_{};

    static StartupResult InspectStartup(const std::wstring& image,
                                       std::optional<int> selection,
                                       const startup_cleanup::View& previous){
        StartupResult result;
        auto hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        if(FAILED(hr)){result.view.hr=hr;return result;}
        struct Apartment { ~Apartment(){CoUninitialize();} } apartment;
        if(selection){
            auto desired=*selection==1?logon::State::scheduled:logon::State::off;
            const bool ok=startup_cleanup::recovery(previous)
                ?startup_cleanup::repair(*selection==1,image,previous,result.error)
                :logon::Change(desired,image,logon::Key,result.error);
            if(!ok&&result.error.empty())result.error=L"无法更改启动方式，请检查当前账户权限。";
        }
        result.view=startup_cleanup::read(image);
        return result;
    }
    void ShowStartup(StartupResult result){
        if(!startupChoice_||popupLife_[0].closed)return;
        using Case=tb::cleanup_shape::StartupCase;
        startupView_=std::move(result.view);
        const auto kind=startupView_.mode;
        startupBinding_=true;
        startupChoice_.PlaceholderText(startup_cleanup::recovery(startupView_)?L"旧启动项":
                                       kind==Case::legacyNormal?L"旧设置":L"不可用");
        startupChoice_.SelectedIndex(kind==Case::scheduled?1:kind==Case::off?0:-1);
        startupChoice_.IsEnabled(kind==Case::off||kind==Case::scheduled||
                                 kind==Case::legacyNormal||startup_cleanup::recovery(startupView_));
        startupBinding_=false;
        Note(startupNote_,result.error.empty()?startup_cleanup::note(startupView_):result.error);
        SettingsContentChanged();
    }
    void RequestStartup(std::optional<int> selection={}){
        if(qa_||sessionEnding_||!startupChoice_||startupWork_.valid())return;
        startupChoice_.IsEnabled(false);
        startupWriting_=selection.has_value();
        try{
            startupWork_=DispatchBackground(wake_,[image=logon::Image(),selection,previous=startupView_]{
                return InspectStartup(image,selection,previous);
            });
        }catch(...){startupWriting_=false;ShowStartup({{},L"启动项检查未完成，请重新打开设置。"});}
    }
    void ProgressStartup(){
        if(!startupWork_.valid()||startupWork_.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready)return;
        startupWriting_=false;
        StartupResult result;
        try{result=startupWork_.get();}catch(...){result.error=L"无法读取启动项。";}
        ShowStartup(std::move(result));
    }
    void ReleaseStartupView(){
        startupChoice_=nullptr;startupNote_=nullptr;
        if(!startupWriting_)startupWork_={}; // No worker captures XAML or Desktop.
    }
    C::TextBlock AddStartupSetting(C::StackPanel const& items){
        startupChoice_=C::ComboBox{};
        SetName(startupChoice_,L"开机启动");
        for(auto label:{L"关闭",L"管理员启动"})startupChoice_.Items().Append(box_value(label));
        startupChoice_.IsEnabled(false);
        startupChoice_.PlaceholderText(qa_?L"不可用":L"检查中…");
        startupNote_=fluent::Label(L"",L"CaptionTextBlockStyle");
        startupNote_.TextWrapping(X::TextWrapping::Wrap);
        startupNote_.Margin({46,0,14,8});
        Note(startupNote_,L"");
        std::weak_ptr<int> guard=popupLife_[0].events;
        startupChoice_.SelectionChanged([this,guard](auto&&,auto&&){
            if(!guard.lock()||startupBinding_||!startupChoice_.IsEnabled())return;
            const int index=startupChoice_.SelectedIndex();
            if(index==0||index==1)RequestStartup(index);
        });
        AddSetting(items,SettingGlyph::Power,L"开机启动",startupChoice_,true);
        items.Children().Append(startupNote_);
        RequestStartup();
        return startupNote_;
    }

