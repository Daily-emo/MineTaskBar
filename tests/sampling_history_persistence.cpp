#include "../src/sampling/history_writer.hpp"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace tb;
using namespace std::chrono_literals;
using Clock=std::chrono::steady_clock;
unsigned checks{};
#define expect(x) do{if(!(x)){std::fprintf(stderr,"FAIL history writer line %d: %s, win32=%lu\n",__LINE__,#x,GetLastError());std::exit(1);}++checks;}while(0)
constexpr unsigned day=20261228;

struct Gate {
    std::mutex mx;
    std::condition_variable cv;
    bool blocked{},entered{};
    void pause(){
        std::unique_lock lock(mx);
        entered=true;cv.notify_all();
        if(!cv.wait_for(lock,8s,[&]{return !blocked;}))std::abort();
    }
    bool seen(std::chrono::milliseconds wait=4000ms){
        std::unique_lock lock(mx);
        return cv.wait_for(lock,wait,[&]{return entered;});
    }
    void release(){std::lock_guard lock(mx);blocked=false;cv.notify_all();}
};
struct Trace {
    Gate load,write;
    std::atomic_uint loaded{},available{},adds{},attempts{},forced{},done{},failed{};
};
struct Instrumented : Ledger {
    Trace& trace;
    Instrumented(const std::wstring& path,Trace& t):Ledger(path),trace(t){}
    bool load(){
        trace.load.pause();
        const bool ok=Ledger::load();++trace.loaded;return ok;
    }
    void add(unsigned d,Bytes b){++trace.adds;Ledger::add(d,b);}
    bool flush(bool force){
        ++trace.attempts;if(force)++trace.forced;
        trace.write.pause();const bool ok=Ledger::flush(force);
        if(!ok)++trace.failed;
        ++trace.done;return ok;
    }
};
using Writer=sampling::HistoryWriter<Instrumented>;
template<class Test>bool until(Test test){
    const auto end=Clock::now()+5s;
    while(!test()){
        if(Clock::now()>=end)return false;
        std::this_thread::sleep_for(2ms);
    }
    return true;
}
bool equals(const Rows& rows,unsigned d,u64 up,u64 down){
    auto it=rows.find(d);
    return it!=rows.end()&&it->second.up==up&&it->second.down==down;
}
Rows persisted(const std::wstring& path){
    Ledger disk(path);expect(disk.load());return disk.rows;
}
void mergeAndDrain(const std::wstring& path){
    {Ledger initial(path);expect(initial.load());initial.add(day,{21,42});expect(initial.flush(true));}
    Trace trace;trace.load.blocked=true;trace.write.blocked=true;
    Writer writer(Instrumented(path,trace),[&]{++trace.available;});
    writer.start(0);writer.start(0);
    expect(trace.load.seen());
    writer.observe(day,{999999,0},100);
    bool ready=true;
    auto opened=writer.capture(&ready);
    auto partial=opened();
    expect(!ready&&!writer.ready()&&equals(partial,day,999999,0));
    trace.load.release();
    expect(until([&]{return trace.available==1;}));
    expect(equals(writer.rows(&ready),day,1000020,42)&&ready);
    writer.observe(day,{},30000);
    writer.observe(day,{1,0},30001);
    writer.observe(day,{},59999);
    expect(!trace.write.seen(70ms)); // 999,999 at the previous review, no early flush.
    writer.observe(day,{},60000);
    expect(trace.write.seen());
    const auto from=Clock::now();
    // The real ledger is pinned inside flush. Combine 10,000 observations,
    // including a midnight boundary, and preserve the outstanding batch once.
    for(unsigned i=0;i<10000;++i)writer.observe(day+(i&1),{2,3},60001+i);
    for(unsigned i=0;i<100;++i)writer.checkpoint();
    const auto captured=writer.capture();
    const auto rows=captured();
    expect(equals(rows,day,1010021,15042)&&equals(rows,day+1,10000,15000));
    writer.requestStop();writer.requestStop();
    const auto elapsed=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-from);
    expect(elapsed<500ms);
    bool stoppedA{},stoppedB{};
    std::thread first([&]{stoppedA=writer.stop();});
    std::thread second([&]{stoppedB=writer.stop();});
    std::this_thread::sleep_until(from+620ms);
    expect(trace.done==0);
    trace.write.release();first.join();second.join();
    expect(stoppedA&&stoppedB&&writer.stop());
    expect(trace.loaded==1&&trace.available==1&&trace.adds==3);
    expect(trace.attempts==2&&trace.forced==1&&trace.failed==0);
    auto disk=persisted(path);
    expect(encode(opened())==encode(partial)&&encode(captured())==encode(rows));
    expect(encode(disk)==encode(rows)&&encode(writer.rows())==encode(rows));
    std::printf("PASS storage blocked >=620 ms: 10000 increments + 100 checkpoint signals + snapshot + "
                "stop requests in %lld us, 2 writes, 3 merged day batches.\n",(long long)elapsed.count());
}
void readRetry(const std::wstring& path){
    {Ledger initial(path);expect(initial.load());initial.add(day,{5000,0});expect(initial.flush(true));}
    Trace t;Writer writer(Instrumented(path,t));
    {
        storageio::Handle deny(CreateFileW(path.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
        expect(deny);writer.start(0);expect(until([&]{return t.loaded==1;}));
        writer.observe(day,{500000,0},1000);
        expect(!writer.ready()&&equals(writer.rows(),day,500000,0));
    }
    writer.observe(day,{},30000);
    expect(until([&]{return writer.ready()&&t.done==1;}));
    expect(equals(writer.rows(),day,505000,0));
    expect(equals(persisted(path),day,5000,0)); // still below the normal threshold
    writer.observe(day,{500000,0},60000);
    expect(until([&]{return t.done==2;}));
    expect(equals(persisted(path),day,1005000,0));
    expect(writer.stop()&&t.loaded==2);
}
void writeRetry(const std::wstring& path){
    Trace t;Writer writer(Instrumented(path,t));writer.start(0);
    expect(until([&]{return writer.ready();}));
    {
        storageio::Handle lock(storageio::transaction(path));expect(lock);
        writer.observe(day,{1,2},200);writer.checkpoint();
        expect(until([&]{return t.done==1;}));
        expect(t.failed==1&&equals(writer.rows(),day,1,2));
        writer.observe(day,{300,400},800);
        expect(equals(writer.rows(),day,301,402));
    }
    writer.checkpoint();expect(until([&]{return t.done==2;}));
    expect(equals(persisted(path),day,301,402));
    writer.observe(day+1,{9,11},1200);
    expect(writer.stop()&&writer.stop());
    auto disk=persisted(path);
    expect(disk.size()==2&&equals(disk,day,301,402)&&equals(disk,day+1,9,11));
}
void detachedSnapshot(const std::wstring& path){
    Trace t;
    auto captured=[&]{
        Writer writer(Instrumented(path,t));writer.start(0);
        expect(until([&]{return writer.ready();}));
        writer.observe(day,{1,7},50);auto first=writer.capture();
        writer.observe(day,{2,8},100);expect(writer.stop());
        return first;
    }();
    Rows copy;
    std::thread consumer([&]{copy=captured();});consumer.join();
    expect(equals(copy,day,1,7)&&equals(persisted(path),day,3,15));
}
void finalFailure(const std::wstring& path){
    Trace t;Writer writer(Instrumented(path,t));writer.start(0);
    expect(until([&]{return writer.ready();}));
    writer.observe(day,{1,2},500);
    storageio::Handle lock(storageio::transaction(path));expect(lock);
    expect(!writer.stop()&&!writer.stop());
    expect(t.attempts==1&&t.failed==1&&equals(writer.rows(),day,1,2));
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=2)return 10;
    std::wstring dir=argv[1];expect(CreateDirectoryW(dir.c_str(),nullptr));
    mergeAndDrain(dir+L"\\merged.dat");
    readRetry(dir+L"\\read.dat");
    writeRetry(dir+L"\\write.dat");
    detachedSnapshot(dir+L"\\snapshot.dat");
    finalFailure(dir+L"\\blocked.dat");
    std::printf("PASS %u history writer checks: initial load, exact threshold, coalescing, "
                "shutdown, retry and terminal failures.\n",checks);
    return 0;
}
