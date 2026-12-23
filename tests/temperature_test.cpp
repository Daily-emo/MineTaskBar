#include "../src/core/live_temperature.hpp"
#include <cassert>
#include <cstdio>
int main(){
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
