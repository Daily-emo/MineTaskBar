// Zig may define NDEBUG for optimized builds. This is a test executable.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../src/ui/r30/settings_trend.hpp"
#include <cassert>
#include <cstdio>
#include <limits>
#include <utility>
#include <vector>
using taskbar::SettingsTrend;
struct Point {float X{},Y{};};
using Projection=taskbar::TrendProjection<Point>;

static std::vector<int> segments(const Projection& view){
    std::vector<int> lengths;
    view.Segments([&](auto first,auto end){lengths.push_back(int(end-first));});
    return lengths;
}

static void projectionChanges(){
    SettingsTrend t;
    Projection view;
    auto render=[&]{return view.Update(t,84.5f,28);};
    assert(!render() && view.used==0);
    for(int i=0;i<24;++i)t.Push(42.,i*400);
    assert(render() && view.used==24);
    assert(segments(view)==std::vector<int>{24});
    assert(!render());
    // The visible points stay fixed even as a flat series slides at irregular intervals.
    for(auto at:{9600u,10008u,10500u}){
        t.Push(42.,at);
        assert(!render() && view.revision==t.revision && view.used==24);
    }
    t.Push(43.,10900);
    assert(render());
    assert(view.Update(t,84.5f,34));
    assert(view.Update(t,85,34));
    assert(view.Update(t,4,34) && t.Visible(4)==1 && view.used==0);
    assert(render() && view.used==24);
    // No view updates while minimized. An entire ring can wrap before the first restore.
    const auto previous=view.revision;
    for(int i=1;i<=512;++i)t.Push(double(i%27),10900+i*400);
    assert(t.revision==previous+512&&view.revision==previous);
    assert(render() && view.revision==t.revision && view.used==24);
    assert(!render());
    puts("PASS series-local rendering, timestamp-only changes, resize and deferred repaint");
}

static void discontinuities(){
    taskbar::SettingsHistory history;
    tb::Snapshot frame{};
    auto sample=[&](unsigned i,tb::TempViewState state){
        frame.sequence=i;frame.at=i*400;frame.cpu=double(i);frame.ram=50.;
        frame.temperatureView={state,42.+i};
        assert(history.Observe(frame));
    };
    Projection cpu,temp;
    for(int i=1;i<=3;++i)sample(i,tb::TempViewState::Fresh);
    auto render=[&]{return temp.Update(history.series[2],200,28);};
    render();
    sample(4,tb::TempViewState::Held);
    sample(5,tb::TempViewState::Unavailable);
    assert(!render()&&temp.revision==3&&history.series[0].revision==5);
    sample(6,tb::TempViewState::Fresh);sample(7,tb::TempViewState::Fresh);
    assert(render()&&temp.used==5);
    assert((segments(temp)==std::vector<int>{3,2}));
    cpu.Update(history.series[0],200,28);
    assert(segments(cpu)==std::vector<int>{7});
    assert(!history.Observe(frame));
    sample(9,tb::TempViewState::Fresh);sample(10,tb::TempViewState::Fresh);
    cpu.Update(history.series[0],200,28);
    assert((segments(cpu)==std::vector<int>{7,2}));
    SettingsTrend t;
    t.Push(12.,100);t.Push(13.,500);
    t.Push(std::nullopt,900);t.Push(std::numeric_limits<double>::infinity(),1300);
    t.Push(14.,1700);t.Push(15.,2100);
    t.Push(16.,4200);t.Push(17.,4600);
    Projection view;
    view.Update(t,200,28);
    assert((segments(view)==std::vector<int>{2,2,2}));
    assert(t.count==6&&t.revision==6);
    for(int i=1;i<=512;++i)t.Push(17.,4600+i*400);
    view.Update(t,2000,28);
    assert(segments(view)==std::vector<int>{512});
    // A silent time jump splits the line even when every plotted Y is identical.
    SettingsTrend flat;
    for(auto at:{1000u,1400u,1800u,2200u})flat.Push(42.,at);
    Projection narrow;
    assert(narrow.Update(flat,14.5f,28) && segments(narrow)==std::vector<int>{4});
    flat.Push(42.,2200+taskbar::Reading::ttl);
    assert(narrow.Update(flat,14.5f,28) && segments(narrow)==std::vector<int>{3});
    flat.Push(42.,4700);
    assert(narrow.Update(flat,14.5f,28) && (segments(narrow)==std::vector<int>{2,2}));
    flat.Push(42.,100);
    assert(narrow.Update(flat,14.5f,28) && segments(narrow)==std::vector<int>{2});
    flat.Push(42.,500);
    assert(narrow.Update(flat,14.5f,28) && (segments(narrow)==std::vector<int>{2,2}));
    puts("PASS invalid, held, skipped and expired samples split only affected curves; ring wrap and clock reset");
}

static auto plot(const SettingsTrend& series){
    std::vector<std::pair<float,float>> points;
    series.Plot(84.5f,28,[&](float x,float y){points.emplace_back(x,y);});
    return points;
}

int main(){
    projectionChanges();
    discontinuities();
    SettingsTrend t;
    assert(plot(t).empty());
    t.Push(20);assert(plot(t).empty());
    t.Push(20);auto p=plot(t);
    assert(p.size()==2&&p[0].second==14&&p[1].second==14&&p[1].first==82.5f);
    t.Push(21);p=plot(t);
    assert(p[1].second>p[2].second&&p[1].second-p[2].second<2);
    t.Push(std::nullopt);t.Push(std::numeric_limits<double>::quiet_NaN());
    t.Push(std::numeric_limits<double>::infinity());assert(plot(t)==p);
    for(int i=0;i<600;++i)t.Push(i);
    p=plot(t);
    assert(p.size()==24&&p.front().first==2&&p.back().first==82.5f);
    assert(t.count==512);for(int i=0;i<512;++i)assert(t.At(i)==88+i);
    assert(p.front().second==25&&p.back().second==3);
    puts("PASS ring wrap, bounds, flat series, small changes and missing values");

    taskbar::SettingsHistory history;
    tb::Snapshot frame{};
    auto publish=[&](unsigned i){
        frame.sequence=i;frame.cpu=double(i);frame.ram=double(100-i);
        frame.temperatureView={tb::TempViewState::Fresh,40.+i};
        assert(history.Observe(frame));
    };
    assert(!history.Observe(frame));
    for(unsigned i=1;i<=16;++i)publish(i);
    // First view is created well after process startup. Repainting is read-only.
    for(const auto& series:history.series){
        auto first=plot(series);
        assert(first.size()==16&&first==plot(series));
    }
    assert(!history.Observe(frame));
    frame.sequence=15;assert(!history.Observe(frame));
    // There is no view during the next 36 publications. Reopen on the last 24.
    for(unsigned i=17;i<=52;++i)publish(i);
    for(const auto& series:history.series)assert(plot(series).size()==24);
    assert(history.series[0].At(28)==29&&history.series[0].At(51)==52);
    assert(history.series[1].At(28)==71&&history.series[1].At(51)==48);
    assert(history.series[2].At(28)==69&&history.series[2].At(51)==92);

    const auto lastTemp=plot(history.series[2]);
    frame.sequence=53;frame.cpu=53.;frame.temperatureView.state=tb::TempViewState::Held;
    assert(history.Observe(frame)&&plot(history.series[2])==lastTemp);
    frame.sequence=54;frame.cpu=54.;frame.temperatureView={tb::TempViewState::Unavailable,{}};
    assert(history.Observe(frame)&&plot(history.series[2])==lastTemp);
    assert(history.series[0].At(53)==54&&history.series[2].At(28)==69);
    publish(55);assert(history.series[2].At(29)==70&&history.series[2].At(52)==95);
    taskbar::SettingsHistory restart;
    assert(!restart.sequence&&plot(restart.series[0]).empty());
    puts("PASS first open, repeated replay, duplicate delivery, closed interval, reopen, held readings and process restart");
}
