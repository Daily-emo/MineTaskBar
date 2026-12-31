#pragma once
#include <array>
#include <string>
#include <string_view>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>

namespace taskbar {
namespace X=winrt::Microsoft::UI::Xaml;
namespace C=X::Controls;
namespace M=X::Media;
using Color=winrt::Windows::UI::Color;
using Labels=std::array<std::wstring_view,6>;
inline constexpr Labels ComparisonFixture={L"45.0 KB/s",L"8.48 KB/s",L"CPU: 31 %",L"RAM: 61 %",L"CPU: 54 °C",L"  3.79 GHz"};
inline constexpr Labels EmptyReadout={L"0.00 KB/s",L"0.00 KB/s",L"CPU: 00 %",L"RAM: 00 %",L"CPU: 00 °C",L"0.00 GHz"};
inline constexpr Color Pink{255,255,160,192}, Blue{255,87,192,255}, Ink{255,90,90,90}, Ground{255,216,236,243}, WarningInk{255,209,52,56};

// Keep the entire label in one TextBlock so font, baseline, spacing and
// alignment are shared. Only the digits ever receive a local foreground.
class TemperatureText {
    std::array<X::Documents::Run,3> parts_{nullptr,nullptr,nullptr};
    M::SolidColorBrush warning_{nullptr};
    std::wstring shown_;
    bool numeric_{},hot_{};
public:
    bool Set(C::TextBlock const& label,std::wstring_view value,bool hot){
        const bool changed=!parts_[0]||value!=shown_;
        if(!parts_[0]){
            auto inlines=label.Inlines();
            inlines.Clear();
            for(auto& part:parts_){
                part=X::Documents::Run{};
                inlines.Append(part);
            }
        }
        if(changed){
            constexpr std::wstring_view digits=L"0123456789";
            const auto first=value.find_first_of(digits);
            numeric_=first!=value.npos;
            const auto begin=numeric_?first:value.size();
            const auto after=value.find_first_not_of(digits,begin);
            const auto end=after==value.npos?value.size():after;
            const std::wstring_view text[]{value.substr(0,begin),value.substr(begin,end-begin),value.substr(end)};
            for(size_t i=0;i<parts_.size();++i){
                if(std::wstring_view{parts_[i].Text()}!=text[i])parts_[i].Text(winrt::hstring{text[i]});
            }
            shown_.assign(value);
        }
        hot=hot&&numeric_;
        if(hot!=hot_){
            if(hot){
                if(!warning_)warning_=M::SolidColorBrush(WarningInk);
                parts_[1].Foreground(warning_);
            }else parts_[1].ClearValue(X::Documents::TextElement::ForegroundProperty());
            hot_=hot;
        }
        return changed;
    }
};

class Module {
    C::Canvas surface_;
    std::array<C::TextBlock,6> cells_;
    TemperatureText temperature_;
    static int TemperatureSpacing(std::wstring_view value){
        // WinUI spacing is in 1/1000 em. Keep the 62 DIP column and full label at 100+.
        return value.size()>std::wstring_view(L"CPU: 99 °C").size()&&value.starts_with(L"CPU: ")?-60:0;
    }
    bool PutText(size_t index,std::wstring_view value){
        winrt::hstring text{value};
        if(cells_[index].Text()==text)return false;
        cells_[index].Text(text);return true;
    }
    bool PutTemperature(std::wstring_view value,bool hot){
        if(!temperature_.Set(cells_[4],value,hot))return false;
        const int spacing=TemperatureSpacing(value);
        if(cells_[4].CharacterSpacing()!=spacing)cells_[4].CharacterSpacing(spacing);
        return true;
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
        cells_[5]=Add(L"",150,16,62,Ink);
        cells_[4].TextAlignment(X::TextAlignment::Right);
        cells_[5].TextAlignment(X::TextAlignment::Right);
        Set(fixture?ComparisonFixture:EmptyReadout);
    }
    // A complete six-cell publication is one synchronous UI dispatcher turn.
    // Setters skip equal values; WinUI composites after we return to its dispatcher.
    bool Set(Labels const& values,bool hot=false){
        for(size_t i=0;i<values.size();++i){
            if(i!=4)PutText(i,values[i]);
        }
        return PutTemperature(values[4],hot);
    }
    double TemperatureWidth(std::wstring_view value) const {
        C::TextBlock probe;
        TemperatureText text;
        text.Set(probe,value,false);
        probe.FontFamily(cells_[4].FontFamily());probe.FontSize(cells_[4].FontSize());
        probe.CharacterSpacing(TemperatureSpacing(value));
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
