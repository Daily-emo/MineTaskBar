#include "../src/ui/r30/readout.hpp"
#include <cstdio>
#include <cwchar>
int main(){
    int count=0, failed=0;
    auto expect=[&](const std::wstring& value, const wchar_t* wanted){++count;if(value!=wanted){++failed;std::printf("FAIL case %d\n",count);}};
    taskbar::Readout r{};
    expect(r.cpu.format(false,true),L"00 %");expect(r.ram.format(false,true),L"00 %");
    expect(r.cpu.format(false),L"00%");
    tb::Snapshot s{}; s.sequence=1; s.at=2000;s.cpu=0.;s.ram=1.; r.observe(s,2000);
    expect(r.cpu.format(false,true),L"0 %");expect(r.ram.format(false,true),L"1 %");
    s.at=2200;s.cpu=99.;s.ram=99.8;r.observe(s,2200);
    expect(r.cpu.format(false,true),L"99 %");expect(r.ram.format(false,true),L"100 %");
    s.at=2400;s.cpu=100.;s.ram=100.;r.observe(s,2400);
    expect(r.cpu.format(false,true),L"100 %");expect(r.ram.format(false,true),L"100 %");
    s.at=2600;s.cpu.reset();s.ram.reset();r.observe(s,2600);
    expect(r.cpu.format(false,true),L"00 %");expect(r.ram.format(false,true),L"00 %");
    s.at=2800;s.cpu=62.;s.ram=73.;r.observe(s,2800);
    expect(r.cpu.format(false,true),L"62 %");expect(r.ram.format(false,true),L"73 %");
    r.age(5000);
    expect(r.cpu.format(false,true),L"00 %");expect(r.ram.format(false,true),L"00 %");
    std::printf("Native percent formatting %d checks, %d failures\n",count,failed);
    return failed?1:0;
}
