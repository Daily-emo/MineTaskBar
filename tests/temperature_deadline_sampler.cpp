#include "../src/sampling/sampler.hpp"
#include "../src/ui/r30/readout.hpp"
#include <cstdio>
#include <cstdlib>
#include <memory>

namespace {
using namespace tb;
using namespace std::chrono_literals;
using Clock=sampling::Clock;
#define expect(x) do{if(!(x)){std::fprintf(stderr,"FAIL sampler %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

struct Scripted final: TemperatureSource {
    Temperature read(u64 n) noexcept override{
        Temperature t{};t.sequence=n;
        if(n>=3&&n<=5)std::this_thread::sleep_for(115ms);
        if(n==6)std::this_thread::sleep_for(1850ms);
        if(n>=15&&n<19){t.status=TempStatus::Unavailable;return t;}
        t.status=TempStatus::Valid;t.cpu=n<=2?50:(n<=6?88:57);t.count=2;t.cores={t.cpu,t.cpu-12};
        return t;
    }
};
struct Counters {
    void prime(bool){}
    void reset(){}
    void pinInterface(u64){}
    Snapshot read(u64 n,bool,bool){
        Snapshot v{};v.at=sampling::nowMs();v.sequence=n;v.ram=56;v.cpu=32;v.ghz=3.2;
        v.traffic={true,{100,200},500.,1000.};return v;
    }
};
struct Measurements {
    std::atomic_bool loading{},saving{};
    std::atomic_uint loads{},flushes{};
    std::atomic_uint64_t loadTime{},saveTime{};
};
struct SlowMemoryStore {
    std::shared_ptr<Measurements> trace;
    Rows rows;
    u64 dirty{};
    bool load(){
        ++trace->loads;trace->loading=true;
        const auto start=sampling::nowMs();
        std::this_thread::sleep_for(660ms);
        rows.emplace(20000101,Bytes{11,22});
        trace->loadTime=sampling::nowMs()-start;trace->loading=false;return true;
    }
    void add(unsigned day,Bytes b){expect(ledger_detail::append(rows,day,b));dirty+=b.up+b.down;}
    bool flush(bool final){
        expect(final);
        if(++trace->flushes==1){
            trace->saving=true;
            const auto start=sampling::nowMs();
            std::this_thread::sleep_for(660ms);
            trace->saveTime=sampling::nowMs()-start;trace->saving=false;
        }
        dirty=0;return true;
    }
};
// The monitor must stop accepting work quickly without closing a source
// that still belongs to the temperature worker. History drains independently.
struct BusySource final:TemperatureSource {
    std::mutex mx;std::condition_variable cv;bool reading{},released{};
    Temperature read(u64 sequence)noexcept override{
        std::unique_lock lock(mx);reading=true;cv.notify_all();
        if(!cv.wait_for(lock,5s,[&]{return released;}))std::abort();
        Temperature sample{};sample.sequence=sequence;return sample;
    }
};
struct DrainStore {
    std::atomic_bool& drained;
    Rows rows;u64 dirty{};
    bool load(){return true;}
    void add(unsigned day,Bytes bytes){ledger_detail::append(rows,day,bytes);dirty+=bytes.up+bytes.down;}
    bool flush(bool force){if(force&&dirty==300)drained=true;dirty=0;return true;}
};
void stopDuringRead(){
    std::atomic_bool drained{};
    BusySource source;
    sampling::SamplingLoop<Counters,DrainStore> monitor(nullptr,200,source,DrainStore{drained});
    monitor.start();
    {
        std::unique_lock lock(source.mx);
        expect(source.cv.wait_for(lock,2s,[&]{return source.reading;}));
    }
    const auto start=std::chrono::steady_clock::now();
    monitor.requestCheckpoint();monitor.requestStop();monitor.requestStop();
    const auto elapsed=std::chrono::steady_clock::now()-start;
    expect(elapsed<250ms);
    while(!drained&&std::chrono::steady_clock::now()-start<2s)std::this_thread::sleep_for(2ms);
    expect(drained&&monitor.peek().sequence==1);
    {std::lock_guard lock(source.mx);source.released=true;}source.cv.notify_all();
    expect(monitor.stop()&&monitor.stop());
    std::printf("PASS shutdown signal in %lld us, final history saved during blocked temperature read.\n",
                (long long)std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count());
}
Bytes totals(const Rows& rows){
    Bytes b{};for(const auto& [day,n]:rows){b.up+=n.up;b.down+=n.down;}return b;
}
}
int main(){
    stopDuringRead();
    auto trace=std::make_shared<Measurements>();
    Scripted source;
    sampling::SamplingLoop<Counters,SlowMemoryStore> sampler(nullptr,200,source,SlowMemoryStore{trace});
    const auto start=sampling::nowMs();
    sampler.start();sampler.start();
    u64 last{},firstAt{},maxGap{},before{};
    bool initial{},late{},expired{},recovered{},other{},alarm{},oldEvidence{},checkpoint{};
    unsigned skipped{},duringLoad{},duringSave{};
    while(sampling::nowMs()-start<12000){
        ThermalEvents ev;
        auto v=sampler.peek(&ev);
        if(v.sequence&&v.sequence!=last){
            if(last&&v.sequence!=last+1)++skipped;
            if(!last)firstAt=sampling::nowMs()-start;
            if(before)maxGap=std::max(maxGap,v.at-before);
            before=v.at;last=v.sequence;
            bool loaded=false;const auto count=totals(sampler.rows(&loaded));
            expect(count.up==last*100+(loaded?11:0)&&count.down==last*200+(loaded?22:0));
            if(trace->loading)++duringLoad;
            if(trace->saving)++duringSave;
            if(loaded&&!checkpoint){sampler.requestCheckpoint();checkpoint=true;}
            const auto st=v.temperatureView.state;
            const auto num=v.temperatureView.celsius;
            initial|=last<=2&&st==TempViewState::Fresh&&num==50.;
            late|=st==TempViewState::Held&&num==88.&&v.temperature.status!=TempStatus::Valid;
            expired|=last>=11&&last<18&&st==TempViewState::Unavailable&&!num.has_value();
            recovered|=last>=19&&st==TempViewState::Fresh&&num==57.;
            other|=v.ram&&v.traffic.valid&&last>6&&last<16;
            alarm|=taskbar::Readout{}.temperatureHot(v.temperatureView)||!ev.recent.empty();
            oldEvidence|=st==TempViewState::Held&&v.evidence.consecutive>0;
            if(last>=21)break;
        }
        std::this_thread::sleep_for(3ms);
    }
    sampler.requestStop();sampler.requestStop();
    expect(sampler.stop()&&sampler.stop());
    expect(trace->loads==1&&trace->flushes==2&&sampler.historyReady());
    expect(initial&&late&&expired&&recovered&&other&&!alarm&&!oldEvidence&&!skipped);
    expect(last>=21&&duringLoad>=2&&duringSave>=2&&trace->loadTime>=600&&trace->saveTime>=600);
    const auto total=totals(sampler.rows());
    expect(total.up==last*100+11&&total.down==last*200+22);
    std::printf("PASS real scheduler, simulated I/O: first frame %llu ms, %u frames during %llu ms load, "
                "%u frames during %llu ms save, max start gap %llu ms at 200 ms target, no late alarm or duplicate bytes.\n",
        (unsigned long long)firstAt,duringLoad,(unsigned long long)trace->loadTime.load(),
        duringSave,(unsigned long long)trace->saveTime.load(),(unsigned long long)maxGap);
    return 0;
}
