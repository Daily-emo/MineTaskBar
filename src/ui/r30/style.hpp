#pragma once
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

namespace taskbar::fluent {
namespace X=winrt::Microsoft::UI::Xaml;
namespace C=X::Controls;
inline C::TextBlock Label(std::wstring_view text,const wchar_t* defaultStyle=L"BodyTextBlockStyle"){
    C::TextBlock label;
    label.Text(winrt::hstring{text});
    const auto app=X::Application::Current();
    if(app){
        auto resources=app.Resources();
        auto name=winrt::box_value(defaultStyle);
        if(resources.HasKey(name)){
            auto style=resources.Lookup(name).try_as<X::Style>();
            if(style)label.Style(style);
        }
    }
    return label;
}
inline void Column(C::Grid const& layout,double value,X::GridUnitType unit=X::GridUnitType::Pixel){
    C::ColumnDefinition definition;definition.Width({value,unit});layout.ColumnDefinitions().Append(definition);
}
inline void Row(C::Grid const& layout,X::GridUnitType unit=X::GridUnitType::Auto,double value=1){
    C::RowDefinition definition;definition.Height({value,unit});layout.RowDefinitions().Append(definition);
}
inline void Put(C::Grid const& layout,X::FrameworkElement const& element,int column,int row){
    C::Grid::SetColumn(element,column);C::Grid::SetRow(element,row);layout.Children().Append(element);
}
}
