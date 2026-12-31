#pragma once
#include "readout.hpp"
#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <optional>

namespace taskbar {
// Memory only, three rings occupy about 24 KiB. UI resizes are read-only.
struct SettingsTrend {
    static constexpr int Capacity=512;
    static constexpr float Pitch=3.5f;
    struct Sample { double value{}; std::uint64_t ms{}; };
    std::array<Sample,Capacity> samples{};
    std::bitset<Capacity> breakBefore;
    std::uint64_t revision{};
    int count{},next{};
    bool gap{};
    void Push(std::optional<double> sample,std::uint64_t at=0) noexcept {
        if(!sample||!std::isfinite(*sample)){gap=true;return;}
        const auto last=count?Get(count-1).ms:at;
        breakBefore[next]=count&&(gap||at<last||at-last>=Reading::ttl);
        gap=false;
        samples[next]={*sample,at};
        next=(next+1)%Capacity;
        if(count<Capacity)++count;
        ++revision;
    }
    const Sample& Get(int i) const noexcept{return samples[(next+Capacity-count+i)%Capacity];}
    double At(int i) const noexcept{return Get(i).value;}
    int Visible(float width) const noexcept {
        if(!std::isfinite(width)||width<4)return 0;
        return (std::min)(count,1+int((std::min)((width-4)/Pitch,float(Capacity-1))));
    }
    std::uint64_t Span(float width) const noexcept{
        const auto n=Visible(width);
        if(n<2)return 0;
        const auto first=Get(count-n).ms,last=Get(count-1).ms;
        return last>=first?last-first:0;
    }
    template<class Add> void Project(float width,float height,Add add) const {
        const auto n=Visible(width);
        if(n<2||height<6||!std::isfinite(height))return;
        double lo=At(count-n),hi=lo;
        for(int i=count-n+1;i<count;++i){lo=(std::min)(lo,At(i));hi=(std::max)(hi,At(i));}
        const double span=(std::max)(12.,hi-lo),mid=(hi+lo)*.5;
        for(int i=count-n;i<count;++i){
            const bool start=i==count-n||breakBefore[(next+Capacity-count+i)%Capacity];
            add(width-2-Pitch*(count-1-i),float(height*.5-(height-6)*(At(i)-mid)/span),start);
        }
    }
    template<class Add> void Plot(float width,float height,Add add) const {
        Project(width,height,[&](float x,float y,bool){add(x,y);});
    }
};

// Pure per-view cache. A new reading can change the time span without moving
// any visible point, or move the curve without changing the tooltip.
template<class Point> struct TrendProjection {
    struct Changes { bool curve{},tip{}; };
    std::array<Point,SettingsTrend::Capacity> points{};
    std::bitset<SettingsTrend::Capacity> starts;
    std::uint64_t revision{},tenths{};
    float width{},height{};
    int used{},visible{-1};
    Changes Update(const SettingsTrend& series,float w,float h) noexcept {
        if(visible>=0&&revision==series.revision&&width==w&&height==h)return {};
        width=w;height=h;revision=series.revision;
        const int n=series.Visible(w);
        const auto span=series.Span(w);
        const auto duration=span/100+(span%100>=50);
        Changes changed{false,visible!=n||duration!=tenths};
        visible=n;tenths=duration;
        int index=0;
        series.Project(w,h,[&](float x,float y,bool start){
            auto& p=points[index];
            if(index>=used||p.X!=x||p.Y!=y||starts[index]!=start){
                p={x,y};starts[index]=start;changed.curve=true;
            }
            ++index;
        });
        if(used!=index)changed.curve=true;
        used=index;
        return changed;
    }
    template<class Draw> void Segments(Draw draw) const {
        for(int first=0;first<used;){
            int end=first+1;
            while(end<used&&!starts[end])++end;
            if(end-first>=2)draw(points.data()+first,points.data()+end);
            first=end;
        }
    }
};
struct SettingsHistory {
    std::array<SettingsTrend,3> series{};
    std::uint64_t sequence{};
    bool Observe(const tb::Snapshot& frame) noexcept {
        if(frame.sequence<=sequence)return false;
        if(sequence&&frame.sequence-sequence>1)for(auto& item:series)item.gap=true;
        sequence=frame.sequence;
        series[0].Push(frame.cpu,frame.at);
        series[1].Push(frame.ram,frame.at);
        series[2].Push(frame.temperatureView.state==tb::TempViewState::Fresh?
                       frame.temperatureView.celsius:std::nullopt,frame.at);
        return true;
    }
};
}
