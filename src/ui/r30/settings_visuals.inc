// Native settings resources and layout, included inside Desktop.
    static X::ResourceDictionary SettingsResources(){
        // Use the system control palette. Only the three strokes need custom theme colors.
        return X::Markup::XamlReader::Load(LR"xml(
<ResourceDictionary xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
 xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
  <ResourceDictionary.ThemeDictionaries>
    <ResourceDictionary x:Key="Light">
      <SolidColorBrush x:Key="CpuInk" Color="#0067C0"/>
      <SolidColorBrush x:Key="MemoryInk" Color="#008377"/>
      <SolidColorBrush x:Key="TemperatureInk" Color="#BC5510"/>
    </ResourceDictionary>
    <ResourceDictionary x:Key="Dark">
      <SolidColorBrush x:Key="CpuInk" Color="#69B9FF"/>
      <SolidColorBrush x:Key="MemoryInk" Color="#5EDBC4"/>
      <SolidColorBrush x:Key="TemperatureInk" Color="#FFAC69"/>
    </ResourceDictionary>
    <ResourceDictionary x:Key="HighContrast">
      <StaticResource x:Key="CpuInk" ResourceKey="SystemColorWindowTextColorBrush"/>
      <StaticResource x:Key="MemoryInk" ResourceKey="SystemColorWindowTextColorBrush"/>
      <StaticResource x:Key="TemperatureInk" ResourceKey="SystemColorWindowTextColorBrush"/>
    </ResourceDictionary>
  </ResourceDictionary.ThemeDictionaries>
  <Style x:Key="SettingsRowLabel" TargetType="TextBlock" BasedOn="{StaticResource BodyTextBlockStyle}">
    <Setter Property="Foreground" Value="{ThemeResource TextFillColorPrimaryBrush}"/>
  </Style>
  <Style x:Key="SettingsDetailHeading" TargetType="TextBlock" BasedOn="{StaticResource BodyStrongTextBlockStyle}">
    <Setter Property="Foreground" Value="{ThemeResource TextFillColorPrimaryBrush}"/>
  </Style>
  <Style x:Key="SettingsDetailSecondary" TargetType="TextBlock" BasedOn="{StaticResource CaptionTextBlockStyle}">
    <Setter Property="Foreground" Value="{ThemeResource TextFillColorSecondaryBrush}"/>
  </Style>
  <Style x:Key="SettingsReading" TargetType="TextBlock" BasedOn="{StaticResource SubtitleTextBlockStyle}">
    <Setter Property="Foreground" Value="{ThemeResource TextFillColorPrimaryBrush}"/>
  </Style>
  <Style x:Key="SettingsRule" TargetType="Border">
    <Setter Property="Background" Value="{ThemeResource DividerStrokeColorDefaultBrush}"/>
  </Style>
  <Style x:Key="SettingsSurface" TargetType="Border">
    <Setter Property="Background" Value="{ThemeResource CardBackgroundFillColorDefaultBrush}"/>
    <Setter Property="BorderBrush" Value="{ThemeResource CardStrokeColorDefaultBrush}"/>
    <Setter Property="BorderThickness" Value="1"/>
  </Style>
  <Style x:Key="CpuTrend" TargetType="Polyline">
    <Setter Property="Stroke" Value="{ThemeResource CpuInk}"/>
  </Style>
  <Style x:Key="MemoryTrend" TargetType="Polyline">
    <Setter Property="Stroke" Value="{ThemeResource MemoryInk}"/>
  </Style>
  <Style x:Key="TemperatureTrend" TargetType="Polyline">
    <Setter Property="Stroke" Value="{ThemeResource TemperatureInk}"/>
  </Style>
</ResourceDictionary>)xml").as<X::ResourceDictionary>();
    }
    X::Style SettingsStyle(const wchar_t* key) const {
        return settingsPage_.Resources().Lookup(box_value(key)).as<X::Style>();
    }
    C::Border SettingsRule() const {
        C::Border line;line.Style(SettingsStyle(L"SettingsRule"));return line;
    }
    enum class SettingGlyph { Power,Refresh,Pulse,Launch,Thermometer,Info,Folder };
    static C::Viewbox SettingsIcon(SettingGlyph symbol) {
        constexpr const wchar_t* icons[]={L"\uE7E8",L"\uE895",L"\uE9D9",L"\uE8A7",L"\uE9CA",L"\uE946",L"\uE8B7"};
        C::FontIcon glyph;glyph.FontFamily(X::Media::FontFamily(L"Segoe Fluent Icons"));
        glyph.Glyph(icons[unsigned(symbol)]);glyph.FontSize(18);
        C::Viewbox icon;icon.Width(18);icon.Height(18);icon.Child(glyph);
        X::Automation::AutomationProperties::SetAccessibilityView(icon,X::Automation::Peers::AccessibilityView::Raw);
        return icon;
    }
    C::StackPanel SettingsCard(const wchar_t* id,double top=0) const {
        C::Border card;card.CornerRadius(SettingsCorners);card.Style(SettingsStyle(L"SettingsSurface"));
        SettingsId(card,id);card.Margin({0,top,0,0});
        C::StackPanel items;card.Child(items);settingsPage_.Children().Append(card);return items;
    }
    void AddSetting(C::StackPanel const& items,SettingGlyph symbol,std::wstring_view label,
                    X::FrameworkElement const& input,bool first=false,bool widePath=false){
        if(!first){
            auto divider=SettingsRule();divider.Height(1);divider.Margin({46,0,14,0});
            items.Children().Append(divider);
        }
        C::Grid line;line.MinHeight(54);line.ColumnSpacing(12);line.Padding({14,4,14,4});
        fluent::Column(line,20);fluent::Column(line,2,X::GridUnitType::Star);fluent::Column(line,1,X::GridUnitType::Star);
        auto choice=line.ColumnDefinitions().GetAt(2);choice.MinWidth(SettingsChoiceWidth);choice.MaxWidth(212);
        auto title=DetailText(label);title.VerticalAlignment(X::VerticalAlignment::Center);
        title.TextWrapping(X::TextWrapping::Wrap);
        if(widePath)chooseAppRow_=line;else settingsInputs_.push_back(input);
        input.HorizontalAlignment(X::HorizontalAlignment::Stretch);input.VerticalAlignment(X::VerticalAlignment::Center);
        fluent::Put(line,SettingsIcon(symbol),0,0);fluent::Put(line,title,1,0);fluent::Put(line,input,2,0);
        items.Children().Append(line);
    }
