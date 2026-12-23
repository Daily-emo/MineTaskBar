#include "../src/sampling/sampler.hpp"
#include <cstdio>
#include <filesystem>
namespace {
using namespace tb;
struct Scripted final:TemperatureSource{
 Temperature read(u64 n) noexcept override{
   Temperature t{};t.sequence=n;
   if(n>=3&&n<=5)std::this_thread::sleep_for(std::chrono::milliseconds(115));
   if(n==6)std::this_thread::sleep_for(std::chrono::milliseconds(1850));
   if(n>=15&&n<19){t.status=TempStatus::Unavailable;return t;}
   t.status=TempStatus::Valid;t.cpu=n<=2?50:(n<=6?88:57);t.count=2;t.cores={t.cpu,t.cpu-12};return t;
 }
};
}
int main(int argc,char**argv){
 if(argc!=2)return 2;
 using namespace tb;std::filesystem::path dir=std::filesystem::path(argv[1]);std::filesystem::create_directories(dir);
 Scripted source;Sampler s(nullptr,dir.wstring(),200,source);
 s.start();u64 last{};bool initial{},late{},expired{},recovered{},other{},alarm=false,oldEvidence=false;unsigned skipped{};
 const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(28);std::chrono::steady_clock::time_point origin{};
 while(std::chrono::steady_clock::now()<end){
    ThermalEvents ev;auto v=s.peek(&ev);
    if(v.sequence!=last && v.sequence){
       if(last&&v.sequence!=last+1)++skipped;
       last=v.sequence;if(origin==std::chrono::steady_clock::time_point{})origin=std::chrono::steady_clock::now();
       const auto st=v.temperatureView.state;const auto num=v.temperatureView.celsius;
       initial|=v.sequence<=2&&st==TempViewState::Fresh&&num==50.;
       late|=(st==TempViewState::Held&&num==88.&&v.temperature.status!=TempStatus::Valid);
       expired|=v.sequence>=11&&v.sequence<18&&st==TempViewState::Unavailable&&!num.has_value();
       recovered|=v.sequence>=19&&st==TempViewState::Fresh&&num==57.;
       other|=(v.ram&&v.traffic.valid&&v.sequence>6&&v.sequence<16);
       alarm|=v.temperatureView.spreadWarning||!ev.recent.empty();
       oldEvidence|=st==TempViewState::Held&&v.evidence.consecutive>0;
       std::printf("seq=%llu at=%llu view=%d c=%.0f raw=%d net=%d evidence=%u recorded=%u\n",
          (unsigned long long)last,(unsigned long long)v.at,(int)st,num.value_or(-999),(int)v.temperature.status,(int)v.traffic.valid,v.evidence.consecutive,(unsigned)ev.recent.size());
       if(last>=21)break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
 }
 s.stop();
 bool ok=initial&&late&&expired&&recovered&&other&&!alarm&&!oldEvidence&&!skipped;
 std::printf("%s actual Sampler: fresh=%d late=%d expiry=%d recovered=%d live-other-data=%d false-alarm=%d held-evidence=%d skipped-publications=%u; no HAWK or cleanup.\n",ok?"PASS":"FAIL",initial,late,expired,recovered,other,alarm,oldEvidence,skipped);
 return ok?0:1;
}