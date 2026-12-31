#pragma once
#include "readout.hpp"
#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <optional>

namespace taskbar {
// Only the latest timestamp is needed to detect gaps between valid readings.
struct SettingsTrend {
    static constexpr int Capacity=512;
    static constexpr float Pitch=3.5f;
    std::array<double,Capacity> samples{};
    std::bitset<Capacity> breakBefore;
    std::uint64_t revision{},lastAt{};
    int count{},next{};
    bool gap{};
    void Push(std::optional<double> sample,std::uint64_t at=0) noexcept {
        if(!sample||!std::isfinite(*sample)){gap=true;return;}
        breakBefore[next]=count&&(gap||at<lastAt||at-lastAt>=Reading::ttl);
        lastAt=at;
        gap=false;
        samples[next]=*sample;
        next=(next+1)%Capacity;
        if(count<Capacity)++count;
        ++revision;
    }
    double At(int i) const noexcept{return samples[(next+Capacity-count+i)%Capacity];}
    int Visible(float width) const noexcept {
        if(!std::isfinite(width)||width<4)return 0;
        return (std::min)(count,1+int((std::min)((width-4)/Pitch,float(Capacity-1))));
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

// Only changed coordinates or segment boundaries need a WinUI redraw.
template<class Point> struct TrendProjection {
    std::array<Point,SettingsTrend::Capacity> points{};
    std::bitset<SettingsTrend::Capacity> starts;
    std::uint64_t revision{};
    float width{},height{};
    int used{};
    bool Update(const SettingsTrend& series,float w,float h) noexcept {
        if(revision==series.revision&&width==w&&height==h)return false;
        width=w;height=h;revision=series.revision;
        bool changed=false;
        int index=0;
        series.Project(w,h,[&](float x,float y,bool start){
            auto& p=points[index];
            if(index>=used||p.X!=x||p.Y!=y||starts[index]!=start){
                p={x,y};starts[index]=start;changed=true;
            }
            ++index;
        });
        if(used!=index)changed=true;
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
