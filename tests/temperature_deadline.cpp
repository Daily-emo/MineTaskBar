#include "../src/sampling/temperature_lane.hpp"
#include "../src/core/live_temperature.hpp"
#include "../src/core/thermal_events.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <limits>
using namespace tb;
namespace {
using Tick=std::uint64_t;
using Clock=std::chrono::steady_clock;
Tick ms(){return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();}
int count=0,bad=0;
void check(bool b,const char* note){++count;if(!b){++bad;std::printf("FAIL %s\n",note);}}
Temperature val(Tick seq,double value){Temperature v{};v.sequence=seq;v.status=TempStatus::Valid;v.cpu=value;v.cores={value,value-26};v.count=2;return v;}
Temperature err(Tick n,TempStatus s=TempStatus::Unavailable){Temperature v{};v.sequence=n;v.status=s;return v;}
bool is(const TempFrameView& v,TempViewState s,std::optional<double> d={}){return v.state==s&&v.celsius==d;}
struct Pipeline {
  TemperatureDeadlineView retain;TemperatureDisplayPolicy normal;ThermalEvents episodes;LiveTemperature evidence;
  TempFrameView put(TemperatureDelivery d,Tick now){
    const auto& raw=d.current;
    episodes.update(raw,now,111+raw.sequence);evidence.observe(raw,raw.sequence,now);
    return retain.apply(d,normal.update(raw,raw.sequence,now),now);
  }
};
TemperatureDelivery delivery(Temperature r,Tick at,bool timeout=false,std::optional<CompletedTemperature> late={}) {
    return {r,at,timeout,late};
}
class Controlled final:public TemperatureSource {
public:std::mutex mx;std::condition_variable cv;Tick block{},released{},finished{},lastRead{};
  Temperature read(Tick n) noexcept override{
    std::unique_lock lk(mx);lastRead=n;cv.notify_all();
    if(n==block)cv.wait(lk,[&]{return released>=n;});
    finished=n;cv.notify_all();return val(n,n==2?91:(n==3?63:50));
  }
  void hold(Tick n){std::lock_guard lk(mx);block=n;}
  void release(Tick n){std::lock_guard lk(mx);released=n;cv.notify_all();}
  bool waitStarted(Tick n){std::unique_lock lk(mx);return cv.wait_for(lk,std::chrono::seconds(2),[&]{return lastRead>=n;});}
  bool waitDone(Tick n){std::unique_lock lk(mx);return cv.wait_for(lk,std::chrono::seconds(2),[&]{return finished>=n;});}
};
void actual(unsigned rate){
 Controlled src;SampleTemperatureLane lane(src);Pipeline p;
 lane.begin(1,rate);auto a=lane.finish();check(!a.deadlineMiss&&is(p.put(a,ms()),TempViewState::Fresh,50.),"thread normal no artificial wait");
 src.hold(2);lane.begin(2,rate);auto t=Clock::now();auto d=lane.finish();
 const auto waited=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-t).count();
 check(d.deadlineMiss&&d.current.status==TempStatus::Unavailable&&d.current.sequence==2,"deadline does not synthesize raw");
 check(is(p.put(d,ms()),TempViewState::Held,50.),"first genuine timeout holds real reading");
 // Simulate the cleaner's scheduling consequence by controlling the source, not by trimming memory.
 src.release(2);check(src.waitDone(2),"late provider finished");std::this_thread::sleep_for(std::chrono::milliseconds(8));
 src.hold(3);lane.begin(3,rate);auto d3=lane.finish();check(d3.deadlineMiss&&d3.late&&d3.late->sequence==2&&d3.late->cpu==91,"late completion not overwritten");
 check(is(p.put(d3,ms()),TempViewState::Held,91.),"genuine late result replaces stale display, never fresh");
 check(p.episodes.recent.empty()&&!p.evidence.consecutive,"late high cannot cause recorded high/spread or readiness");
 src.release(3);check(src.waitDone(3),"second late provider finished");std::this_thread::sleep_for(std::chrono::milliseconds(8));
 lane.begin(4,rate);auto d4=lane.finish();check(!d4.deadlineMiss&&d4.current.sequence==4
     &&is(p.put(d4,ms()),TempViewState::Fresh,50.),"actual same-frame success wins over earlier real value");
 lane.begin(5,rate);auto d5=lane.finish();check(!d5.late,"consumed late result appears only once");
 std::printf("real worker, refresh=%ums, budget=%ums, blocked finish=%lldms; late seq 2 retained; recovery seq 4\n",rate,std::min(80u,rate/4),(long long)waited);
}
void delayedCounterRead(){
    using namespace std::chrono_literals;
    Controlled source;SampleTemperatureLane lane(source);Pipeline pipeline;
    // finish() sees a completed request in both cases. The actual completion
    // timestamp, not whether wait_until had to sleep, determines its status.
    lane.begin(1,400);
    check(source.waitDone(1),"fast temperature completed while counters run");
    std::this_thread::sleep_for(105ms);
    auto first=lane.finish();
    check(!first.deadlineMiss&&is(pipeline.put(first,ms()),TempViewState::Fresh,50.),
          "on-time completion remains valid if counters take longer");
    source.hold(2);lane.begin(2,200);
    std::this_thread::sleep_for(95ms);
    source.release(2);check(source.waitDone(2),"late reading finished before finish is called");
    std::this_thread::sleep_for(10ms);
    auto delayed=lane.finish();
    check(delayed.deadlineMiss&&!delayed.late&&delayed.current.status==TempStatus::Unavailable,
          "read beyond 50 ms never becomes fresh despite delayed finish");
    pipeline.put(delayed,ms());
    check(!pipeline.evidence.consecutive&&pipeline.episodes.recent.empty(),
          "late high after blocked counters is not a thermal event");
    lane.begin(3,200);auto next=lane.finish();
    check(next.late&&next.late->sequence==2&&next.late->cpu==91&&next.late->originMs==delayed.originMs,
          "late completion delivered once, preserving source tick");
    lane.begin(4,200);check(!lane.finish().late,"late completion was drained");

    source.hold(5);lane.begin(5,200);
    check(source.waitStarted(5),"pre-suspend request active");
    check(lane.finish().deadlineMiss,"pre-suspend request exceeded budget");
    lane.begin(6,200,true);
    source.release(5);check(source.waitDone(5),"pre-resume read completed");
    std::this_thread::sleep_for(10ms);
    auto resumed=lane.finish();
    check(resumed.deadlineMiss&&!resumed.late,"resume discards active old request");
    lane.begin(7,200);auto clean=lane.finish();
    check(!clean.late&&!clean.deadlineMiss&&clean.current.sequence==7,
          "first post-resume observation comes from the new epoch");
}
void deterministic(){
 Pipeline p;auto go=[&](Tick n,Tick at,bool deadline,std::optional<CompletedTemperature> late={}){
   return p.put(delivery(err(n),at,deadline,late),at);
 };
 auto v=p.put(delivery(val(1,55),100),103);check(is(v,TempViewState::Fresh,55.),"fresh baseline");
 v=go(2,300,true);check(is(v,TempViewState::Held,55.),"scheduler miss holds real value");
 v=go(3,500,true,CompletedTemperature{2,300,TempStatus::Valid,84});check(is(v,TempViewState::Held,84.),"late numbers shown with original identity");
 v=go(4,1100,true);check(is(v,TempViewState::Held,84.),"valid <=1200ms");
 v=go(5,1500,true,CompletedTemperature{2,300,TempStatus::Valid,73});check(is(v,TempViewState::Held,84.),"duplicate never changes data/freshness");
 v=go(6,1501,true);check(is(v,TempViewState::Unavailable),"hard 1201ms expiry");
 v=go(7,1600,true);check(is(v,TempViewState::Unavailable),"no oscillation after expiry");
 check(p.episodes.recent.empty()&&!p.evidence.consecutive,"no raw/hot event/hardware evidence from snapshot retention");
 v=p.put(delivery(val(8,63),1700),1701);check(is(v,TempViewState::Fresh,63.),"real immediate recovery after expiry");
 v=go(9,1900,true);v=go(10,2100,true,CompletedTemperature{9,1900,TempStatus::Unavailable,0});
 check(is(v,TempViewState::Held,63.),"first actual provider failure short debounce");
 v=go(11,2200,true,CompletedTemperature{9,1900,TempStatus::Unavailable,0});
 check(is(v,TempViewState::Held,63.),"repeated failure same request not double counted");
 v=go(12,2250,false);check(is(v,TempViewState::Unavailable),"second distinct provider failure immediately visible even within freshness window");
 v=go(13,2300,true,CompletedTemperature{10,2020,TempStatus::Valid,90});check(is(v,TempViewState::Unavailable),"older success cannot conceal newer failure");
 v=go(14,2450,true,CompletedTemperature{13,2300,TempStatus::Valid,60});check(is(v,TempViewState::Held,60.),"new late success recovers");
 v=p.put(delivery(err(15,TempStatus::PermissionDenied),2480),2480);check(is(v,TempViewState::PermissionDenied),"permission immediate");
 v=go(16,2500,true);check(is(v,TempViewState::PermissionDenied),"scheduler delay cannot hide known denial");
 v=go(17,2550,true,CompletedTemperature{16,2500,TempStatus::NotIntegrated,0});check(is(v,TempViewState::NotIntegrated),"late explicit integration error");
 v=p.put(delivery(val(18,54),2620),2620);check(is(v,TempViewState::Fresh,54.),"timely success recovers immediately");
 Pipeline old;auto z=old.put(delivery(err(5),2000,true,CompletedTemperature{4,100,TempStatus::Valid,55}),2000);
 check(is(z,TempViewState::Unavailable),"delayed first completion older than bound never shown");
 Pipeline overlap;overlap.put(delivery(val(1,50),100),100);overlap.put(delivery(err(2),200,true),200);
 z=overlap.put(delivery(err(3),300,false,CompletedTemperature{2,200,TempStatus::Unavailable,0}),300);
 check(is(z,TempViewState::Unavailable),"two real faults arriving on same tick are both counted");
 Pipeline cold;check(is(cold.put(delivery(err(1),100,true),100),TempViewState::Blank),"no initial fiction");
 check(is(cold.put(delivery(err(2),300,true),300),TempViewState::Unavailable),"persistent startup timeout visible");
}
}
int main(){
    PendingTemperature stub;
    Controlled hardware;
    check(!stub.needsWorker()&&hardware.needsWorker(),"only inert temperature sources opt out of worker");
    SampleTemperatureLane lane(stub);
    lane.begin(17,200);
    auto d=lane.finish();
    check(!d.deadlineMiss&&!d.late&&d.current.sequence==17&&d.current.status==TempStatus::NotIntegrated,
          "no-driver source stays synchronous and preserves sequence");
    for(unsigned rate:{200u,250u,400u,500u,750u,1000u})actual(rate);delayedCounterRead();deterministic();
 std::printf("%d checks; %d failures; no cleaner/driver operations\n",count,bad);return bad?EXIT_FAILURE:EXIT_SUCCESS;}
