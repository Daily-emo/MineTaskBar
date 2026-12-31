#include "../src/core/live_temperature.hpp"
#include "../src/ui/r30/readout.hpp"
#include <cassert>
#include <cstdio>
#include <limits>

static void temperatureReadout(){
    using State=tb::TempViewState;
    taskbar::Readout ui;
    tb::TemperatureDisplayPolicy presentation;
    tb::Temperature t{tb::TempStatus::Valid,70,{70,39},2,0};
    auto frame=[&](unsigned seq,double peak){
        t.sequence=seq;t.cpu=t.cores[0]=peak;
        return presentation.update(t,seq,seq*200);
    };
    // A large core spread over multiple consecutive frames never hides the number.
    for(unsigned i=1;i<=4;++i){
        auto v=frame(i,70);
        assert(!ui.temperatureHot(v));
        assert(ui.temperature(v,true)==L"CPU: 70 °C" && ui.temperature(v,false)==L"70 °C");
    }
    for(double c:{80.,81.,84.,85.})assert(!ui.temperatureHot({State::Fresh,c}));
    auto hot=frame(5,86);
    assert(ui.temperatureHot(hot) && ui.temperature(hot,true)==L"CPU: 86 °C");
    assert(ui.temperature(hot,false)==L"86 °C");
    auto cool=frame(6,85);
    assert(!ui.temperatureHot(cool) && ui.temperature(cool,true)==L"CPU: 85 °C");
    auto triple=frame(7,100);
    assert(ui.temperatureHot(triple) && ui.temperature(triple,true)==L"CPU: 100 °C");
    for(auto state:{State::Blank,State::Held,State::Unavailable,State::PermissionDenied,State::NotIntegrated})
        assert(!ui.temperatureHot({state,100.}));
    assert(!ui.temperatureHot({State::Fresh,{}}));
    assert(!ui.temperatureHot({State::Fresh,std::numeric_limits<double>::infinity()}));
    assert(!ui.temperatureHot({State::Fresh,std::numeric_limits<double>::quiet_NaN()}));
    t.status=tb::TempStatus::Unavailable;t.sequence=8;
    auto held=presentation.update(t,8,1600);
    assert(held.state==State::Held && held.celsius==100. && !ui.temperatureHot(held));
    assert(ui.temperature(held,true)==L"CPU: 00 °C" && ui.temperature(held,false)==L"00°C");
    tb::Snapshot s{};s.at=2000;
    ui.observe(s,s.at);
    ui.age(s.at+taskbar::Reading::ttl-1);
    assert(ui.temperatureHot(hot));
    ui.age(s.at+taskbar::Reading::ttl);
    assert(!ui.temperatureHot(hot) && ui.temperature(hot,true)==L"CPU: 00 °C");
    s.at+=taskbar::Reading::ttl;
    ui.observe(s,s.at);
    assert(ui.temperatureHot(hot));
    puts("PASS temperature style: strictly above 85 C, spread, recovery, missing and expired frames");
}
int main(){
    temperatureReadout();
    tb::LiveTemperature check;
    tb::Temperature t{tb::TempStatus::Valid,49,{46,48,49,45},4,0};
    auto push=[&](int n,int ms){t.sequence=n;return check.observe(t,n,ms);};
    assert(!push(1,100)&&!push(2,200)&&push(3,300));
    assert(!check.live(false,true,400)&&!check.live(true,false,400));
    assert(check.live(true,true,400)&&!check.live(true,true,1600));
    assert(!push(3,300));assert(!push(4,400)&&!push(5,500)&&push(6,600));
    t.status=tb::TempStatus::Unavailable;assert(!push(7,700));
    t.status=tb::TempStatus::Valid;assert(!push(8,800)&&!push(9,900)&&!push(11,1000));
    assert(!push(12,2300)&&!push(13,2400));
    t.cores[1]=NAN;assert(!push(14,2500));t.cores[1]=48;
    assert(!push(15,2600)&&!push(16,2700));t.cpu=45;assert(!push(17,2800));
    t.cpu=49;t.count=0;assert(!push(18,2900));t.count=4;
    assert(!push(19,3000)&&!push(20,3100)&&!check.observe(t,21,3200));
    assert(!push(22,3300)&&!push(23,3400)&&push(24,3500));
    puts("PASS live sampling / privilege checks");
}
