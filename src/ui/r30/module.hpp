#pragma once
#include <array>
#include <string_view>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>

namespace taskbar {
namespace X=winrt::Microsoft::UI::Xaml;
namespace C=X::Controls;
namespace M=X::Media;
using Color=winrt::Windows::UI::Color;
using Labels=std::array<std::wstring_view,6>;
inline constexpr Labels ComparisonFixture={L"45.0 KB/s",L"8.48 KB/s",L"CPU: 31 %",L"RAM: 61 %",L"CPU: 54 °C",L"  3.79 GHz"};
inline constexpr Labels EmptyReadout={L"0.00 KB/s",L"0.00 KB/s",L"CPU: — %",L"RAM: — %",L"—",L"  — GHz"};
inline constexpr Color Pink{255,255,160,192}, Blue{255,87,192,255}, Ink{255,90,90,90}, Ground{255,216,236,243}, WarningInk{255,209,52,56};

class Module {
    C::Canvas surface_;
    std::array<C::TextBlock,6> cells_;
    bool temperatureWarning_{};
    bool PutText(size_t index,std::wstring_view value){
        winrt::hstring text{value};
        if(cells_[index].Text()==text)return false;
        cells_[index].Text(text);return true;
    }
    void SetTemperatureStyle(bool warning){
        if(temperatureWarning_==warning)return;
        cells_[4].Foreground(M::SolidColorBrush(warning?WarningInk:Ink));
        temperatureWarning_=warning;
    }
public:
    explicit Module(bool fixture=false) {
        surface_.Width(212);surface_.Height(32);surface_.Background(M::SolidColorBrush(fixture?Ground:Color{0,0,0,0}));
        Add(L"↑: ",0,-1,12,Pink);
        Add(L"↓: ",0,16,12,Blue);
        cells_[0]=Add(L"",13,-1,65,Ink);
        cells_[1]=Add(L"",13,16,65,Ink);
        cells_[2]=Add(L"",79,-1,71,Ink);
        cells_[3]=Add(L"",79,16,71,Ink);
        cells_[4]=Add(L"",150,-1,62,Ink);
        cells_[5]=Add(L"",151,16,61,Ink);
        Set(fixture?ComparisonFixture:EmptyReadout);
    }
    // A complete six-cell publication is one synchronous UI dispatcher turn.
    // Setters skip equal values; WinUI composites after we return to its dispatcher.
    bool Set(Labels const& values,bool warning=false){
        bool temperatureChanged=false;
        for(size_t i=0;i<values.size();++i){
            const bool changed=PutText(i,values[i]);
            if(i==4)temperatureChanged=changed;
        }
        SetTemperatureStyle(warning);
        return temperatureChanged;
    }
    // Presentation-only expiry: reveal the value captured in the last full batch.
    void EndTemperatureAlert(std::wstring_view committed){
        if(!temperatureWarning_)return;
        PutText(4,committed);SetTemperatureStyle(false);
    }
    double TemperatureWidth(std::wstring_view value) const {
        C::TextBlock probe;
        probe.Text(winrt::hstring{value});
        probe.FontFamily(cells_[4].FontFamily());probe.FontSize(cells_[4].FontSize());
        probe.TextWrapping(X::TextWrapping::NoWrap);
        probe.Measure({1000.f,100.f});
        return probe.DesiredSize().Width;
    }
    double TemperatureColumn() const {return cells_[4].Width();}
    C::Canvas Surface() const {return surface_;}
private:
    C::TextBlock Add(std::wstring_view value,double x,double y,double width,Color tint) {
        C::TextBlock text;
        text.Text(winrt::hstring{value});text.FontSize(12);
        text.FontFamily(M::FontFamily(L"Microsoft YaHei"));
        text.Foreground(M::SolidColorBrush(tint));text.Width(width);
        text.TextWrapping(X::TextWrapping::NoWrap);
        C::Canvas::SetLeft(text,x);C::Canvas::SetTop(text,y);surface_.Children().Append(text);
        return text;
    }
};
}
