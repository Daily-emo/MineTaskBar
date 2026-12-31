#include "../src/ui/r30/runtime_schedule.hpp"
#include "../src/ui/r30/readout.hpp"
#include "../src/temperature/deferred_source.hpp"
#include <cassert>
#include <cstdio>
#include <thread>
#include <atomic>
#include <windows.h>

using namespace taskbar::runtime;
using namespace std::chrono_literals;
static int checks;
#define require(expr) do { ++checks; if(!(expr)){std::fprintf(stderr,"FAIL: %s, line %d\n",#expr,__LINE__);return 1;} } while(0)

struct Probe {
    static inline std::atomic_uint created{},closed{},reads{};
    static inline DWORD thread{};
    explicit Probe(const std::wstring&){thread=GetCurrentThreadId();++created;}
    tb::Temperature read(std::uint64_t seq)noexcept{
        ++reads;tb::Temperature t{};t.sequence=seq;t.status=tb::TempStatus::Valid;t.cpu=46;return t;
    }
    bool close()noexcept{++closed;return true;}
};

// One message-only queue, no external window, no sampling or driver. Compare
// the old 100 ms timeout with presentation deadlines under the same 400 ms input.
static int countTimeouts(bool scheduled) {
    auto frame=CreateWaitableTimerW(nullptr,FALSE,nullptr);
    if(!frame)return -1;
    LARGE_INTEGER due{};due.QuadPart=-4000000LL;
    if(!SetWaitableTimer(frame,&due,400,nullptr,nullptr,FALSE)){CloseHandle(frame);return -1;}
    int frames=0,timeouts=0;
    taskbar::Readout display;
    tb::Snapshot v{};v.cpu=50.;v.ram=67.;v.ghz=3.1;
    v.at=GetTickCount64();display.observe(v,v.at);
    const auto end=GetTickCount64()+10000;
    while(frames<10&&GetTickCount64()<end){
        WaitPlan wait;
        if(scheduled)wait.until(GetTickCount64(),display.nextTransition());else wait.within(100);
        wait.until(GetTickCount64(),end);
        auto result=MsgWaitForMultipleObjectsEx(1,&frame,wait.timeout(),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if(result==WAIT_OBJECT_0){
            v.at=GetTickCount64();display.observe(v,v.at);++frames;
        }else if(result==WAIT_TIMEOUT){
            display.age(GetTickCount64());++timeouts;
        }else if(result==WAIT_OBJECT_0+1){
            MSG m{};while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE))DispatchMessageW(&m);
        }else break;
    }
    CancelWaitableTimer(frame);CloseHandle(frame);
    return frames==10?timeouts:-1;
}
int main(){
    WaitPlan idle;
    idle.until(200,std::nullopt);
    require(idle.timeout()==INFINITE);
    idle.until(210,400);idle.within(125);idle.until(10000000000ULL,10000000042ULL);
    require(idle.timeout()==42);
    idle.until(300,301);require(idle.timeout()==1);
    idle.until(301,301);require(idle.timeout()==0);
    WaitPlan distant;distant.within(1ULL<<40);require(distant.timeout()==INFINITE-1);
    taskbar::Readout view;
    tb::Snapshot fresh{};fresh.at=500;fresh.sequence=1;fresh.cpu=50.;fresh.ram=64.;fresh.ghz=3.4;
    view.observe(fresh,500);
    require(view.nextTransition()==1750);
    require(!view.age(1749));
    require(view.age(1750)&&view.cpu.held&&view.nextTransition()==2600);
    require(!view.age(2599));require(view.age(2600)&&view.expired&&!view.nextTransition());
    fresh.at=3000;fresh.sequence++;
    view.observe(fresh,3000);
    require(!view.expired&&!view.cpu.held&&view.nextTransition()==4250);
    // Simulate exactly periodic input, independent of the test runner's load.
    for(unsigned rate:{200u,250u,400u,500u,750u,1000u}){
        unsigned timers=0,frames=0;
        for(Tick now=10000;now<70000;now+=rate){
            fresh.at=now;++fresh.sequence;view.observe(fresh,now);++frames;
            WaitPlan wait;wait.until(now,view.nextTransition());
            if(wait.timeout()<rate)++timers;
        }
        require(timers==0);
        std::printf("%u ms: %u simulated frames/minute, %u extra UI deadline wakeups\n",rate,frames,timers);
    }
    Batch byCount{Batch::Clock::now()};
    for(unsigned i=1;i<Batch::limit;++i)require(!byCount.yieldAfter(byCount.started));
    require(byCount.yieldAfter(byCount.started));
    Batch byTime{Batch::Clock::now()};
    require(!byTime.yieldAfter(byTime.started+3ms));
    require(byTime.yieldAfter(byTime.started+4ms));
    // Exercise the actual Windows message queue without targeting any other HWND.
    MSG msg{};PeekMessageW(&msg,nullptr,WM_USER,WM_USER,PM_NOREMOVE);
    constexpr UINT work=WM_APP+46;
    constexpr unsigned count=4096;
    for(unsigned n=0;n<count;++n)require(PostThreadMessageW(GetCurrentThreadId(),work,n,0));
    unsigned consumed=0,turns=0,largest=0;
    while(consumed<count){
        Batch batch{Batch::Clock::now()};
        while(PeekMessageW(&msg,nullptr,work,work,PM_REMOVE)){
            require(msg.wParam==consumed);++consumed;
            if(batch.yieldAfter(Batch::Clock::now()))break;
        }
        require(batch.count>0);largest=(std::max)(largest,batch.count);++turns;
    }
    require(largest<=Batch::limit&&turns>=count/Batch::limit);
    std::printf("Windows queue: %u messages in order, %u service turns, largest batch %u\n",consumed,turns,largest);
    tb::DeferredTemperature<Probe> lazy(L"fixture");
    require(!Probe::created);
    auto creator=GetCurrentThreadId();
    std::thread worker([&]{lazy.read(1);lazy.read(2);});worker.join();
    require(Probe::created==1&&Probe::reads==2&&Probe::thread!=creator);
    require(lazy.close()&&lazy.close()&&Probe::closed==1);
    require(lazy.read(3).status==tb::TempStatus::Unavailable&&Probe::reads==2);
    tb::DeferredTemperature<Probe> neverStarted(L"fixture");
    require(neverStarted.close()&&Probe::created==1&&Probe::closed==1);
    const int fixed=countTimeouts(false),scheduled=countTimeouts(true);
    require(fixed>=0&&scheduled>=0);
    std::printf("Controlled Win32 wait: 10 frames per run at 400 ms; old timeouts %d, scheduled timeouts %d\n",fixed,scheduled);
    std::printf("PASS deadlines, batch fairness and lazy temperature lifecycle (%d checks)\n",checks);
}

