// Deterministic scheduling checks. No HWND, WinEvent, COM, timers or real sleeps.
#include "../src/ui/r30/placement_policy.hpp"
#include <cstdio>

namespace {
using namespace taskbar::placement_policy;
unsigned checks{},failures{};
void check(bool ok,const char* name){
    ++checks;
    if(!ok){++failures;std::fprintf(stderr,"FAIL %s\n",name);}
}
struct Trace {
    Schedule schedule;
    unsigned probes{},inventories{},retries{},signals{};
    bool priorShell{};
    bool sample(Tick t,bool shell=true,Inventory result=Inventory::Anchored,bool nearby=false,
                bool motion=false,Tick reserved=0,bool changedEnvelope=false){
        const auto probe=schedule.begin(t);
        if(!probe.run)return false;
        ++probes;
        retries+=probe.force;
        const bool changed=priorShell!=shell;
        priorShell=shell;
        schedule.native(t,shell,changed,motion,nearby,reserved);
        const bool deep=schedule.scan(t,changedEnvelope);
        if(deep){
            ++inventories;
            // The host always validates native geometry again after a full inventory.
            schedule.native(t,shell,false,false,nearby,reserved);
            schedule.scanned(t,result);
        }
        signals+=shouldNotify(probes==1,changed,probe.force,shell&&result!=Inventory::Failed);
        return true;
    }
    void report(const char* name) const {
        std::printf("%-16s 10s: probes=%u native_reads=%u full_UIA=%u forced=%u notifications=%u\n",
                    name,probes,probes+inventories,inventories,retries,signals);
    }
};
void idle(){
    Trace idle,neighbor;
    for(Tick t=0;t<10000;++t){
        idle.sample(t);
        neighbor.sample(t,true,Inventory::Anchored,true);
    }
    idle.report("idle");neighbor.report("nearby/fallback");
    check(idle.probes==13&&idle.inventories==5&&idle.signals==1,"idle only polls at native and audit deadlines");
    check(neighbor.probes>=40&&neighbor.probes<=45&&neighbor.inventories==5,"nearby windows keep bounded native checks");
    check(idle.schedule.wait(10000)>0&&idle.schedule.wait(10000)<=1000,"bounded idle timeout");
}
void missing(){
    Trace empty;
    for(Tick t=0;t<10000;++t){
        empty.schedule.request();
        empty.schedule.event(true,true);
        empty.sample(t,false);
    }
    empty.report("missing shell");
    check(empty.probes==12&&empty.inventories==0&&empty.signals==1&&empty.retries==0,
          "missing shell ignores forced feedback and detached event callbacks");
    check(!shouldNotify(false,false,true,false)&&shouldNotify(false,true,false,false),
          "hide once when geometry vanishes, never re-notify an empty retry");
    auto due=empty.schedule.deadline();
    check(due>=10000&&due<11000&&empty.sample(due)&&empty.inventories==1&&empty.signals==2,
          "first restored probe immediately rebuilds the inventory");
    empty.schedule.event(true,false);
    check(empty.sample(due+20,false)&&empty.schedule.wait(due+20)==250,"loss after recovery resets missing-shell backoff");
    check(empty.sample(due+270)&&empty.inventories==2,"second recovery is prompt");
}
void scans(){
    Trace failed,legacy;
    constexpr Tick attempts[]={0,350,1050,2450,4850,7250,9650};
    for(Tick t=0;t<10000;++t){
        const auto count=failed.inventories;
        failed.schedule.event(true,false);
        failed.schedule.request();
        failed.sample(t,true,Inventory::Failed,false,false,0,true);
        if(failed.inventories!=count)check(count<7&&t==attempts[count],"an invalid tree respects exponential retry");
        legacy.schedule.event(true,false);
        legacy.sample(t,true,Inventory::Legacy);
    }
    failed.report("failed + events");legacy.report("legacy + events");
    check(failed.inventories==7&&failed.signals==1,"failure backoff survives events, envelope changes and retries");
    check(legacy.inventories==29,"legacy inventory respects the no-anchor deadline");
    auto& s=failed.schedule;
    check(failed.sample(12050)&&failed.inventories==8,"an inventory can recover after backoff");
    s.event(true,false);
    check(failed.sample(12066)&&failed.inventories==8,"immediate event gets native fast path");
    check(failed.sample(12250)&&failed.inventories==9,"pending dirty tree is eventually rescanned without another event");
}
void bursts(){
    Trace stream,retries,peers;
    for(Tick t=0;t<10000;++t){
        stream.schedule.event(true,true);
        stream.sample(t,true,Inventory::Anchored,false,false,0,true);
        retries.schedule.request();retries.sample(t);
        peers.schedule.event(false,true);peers.sample(t);
    }
    stream.report("tree storm");retries.report("retry storm");peers.report("peer storm");
    check(stream.probes<=680&&stream.inventories==50,"continuous UIA events coalesce without starving audits");
    check(peers.probes<=630&&peers.inventories==5,"peer moves do not cause deep enumeration");
    check(retries.retries==40&&retries.inventories==5&&retries.signals==41,"bounded retry revalidates placement without forcing UIA");
    Trace moving;
    moving.sample(0);moving.schedule.event(false,true);
    check(moving.sample(500,true,Inventory::Anchored,true,true,850),"peer move interrupts idle wait");
    for(Tick t=516;t<=708;t+=16)
        check(moving.sample(t,true,Inventory::Anchored,true,false,850),"16 ms follow-up during a tray animation");
    check(moving.schedule.deadline()==850,"reserved corridor is revisited when its guard expires");
    moving.schedule.expireAt(750);
    check(moving.schedule.wait(710)==40&&moving.schedule.wait(760)==0,"cache expiry shortens a long wait");
}
}
int main(){
    idle();missing();scans();bursts();
    std::printf("placement policy: %u checks, %u failures\n",checks,failures);
    return failures?1:0;
}
