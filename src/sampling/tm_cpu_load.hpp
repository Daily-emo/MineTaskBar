#pragma once
// CPU-load sampling compatible with TrafficMonitor 1.86 and LibreHardwareMonitor
// 0.9.4+b8077435. See CPU_SAMPLING.md. No private drivers or elevated calls.
#include <windows.h>
#include <cpuid.h>
#include <array>
#include <bit>
#include <climits>
#include <cstdint>
#include <algorithm>
namespace taskbar::tm_cpu {
constexpr unsigned Capacity=64;
struct Topology { unsigned package,core,lp; };
inline int FirstSensor(const Topology* ids,unsigned n) noexcept {
    if(!ids||!n||n>Capacity)return -1;
    unsigned package=ids[0].package;
    for(unsigned i=1;i<n;++i)package=(std::min)(package,ids[i].package);
    unsigned slots=0;
    for(unsigned i=0;i<n;++i)slots+=ids[i].package==package;
    const Topology* first=nullptr;
    for(unsigned i=0;i<n;++i){
        const auto& x=ids[i];
        if(x.package!=package||x.lp>=slots)continue;
        if(!first||x.core<first->core||(x.core==first->core&&x.lp<first->lp))first=&x;
    }
    return first?int(first->lp):-1;
}
inline unsigned Width(unsigned slots) noexcept{return slots<=1?0u:std::bit_width(slots-1);}
inline bool LocalTopology(unsigned lp, Topology& out) noexcept {
    unsigned a=0,b=0,c=0,d=0;
    __cpuid_count(0,0,a,b,c,d);
    const auto max=a;
    const bool intel=b==0x756e6547u&&d==0x49656e69u&&c==0x6c65746eu;
    const bool amd=b==0x68747541u&&d==0x69746e65u&&c==0x444d4163u;
    if(!max||(!intel&&!amd))return false;
    __cpuid_count(1,0,a,b,c,d);
    const auto apic=b>>24, coresAndThreads=(b>>16)&255;
    const unsigned family=((a>>20)&255)+((a>>8)&15);
    unsigned threadBits=0,coreBits=0;
    if(intel){
        unsigned cores=1;
        if(max>=4){__cpuid_count(4,0,a,b,c,d);cores=1+((a>>26)&63);}
        threadBits=Width(coresAndThreads/cores);coreBits=Width(cores);
    }else{
        __cpuid_count(0x80000000u,0,a,b,c,d);
        if(a>=0x80000008u){
            __cpuid_count(0x80000008u,0,a,b,c,d);
            coreBits=Width((c&255)+1);
            const auto bits=(c>>12)&15;
            if((family==0x17||family==0x19)&&bits>=4&&bits<=6)coreBits=bits;
        }
    }
    const auto package=apic>>(coreBits+threadBits);
    out={package,(apic>>threadBits)-(package<<coreBits),lp};return true;
}
inline int SelectProcessor() noexcept {
    if(GetActiveProcessorGroupCount()!=1)return -1;
    const auto n=GetActiveProcessorCount(0);
    if(!n||n>Capacity)return -1;
    const auto self=GetCurrentThread();
    GROUP_AFFINITY original{};
    if(!GetThreadGroupAffinity(self,&original)||original.Group!=0)return -1;
    std::array<Topology,Capacity> ids{};
    bool ok=true;
    for(unsigned i=0;i<n;++i){
        GROUP_AFFINITY one{};one.Group=0;one.Mask=KAFFINITY(1)<<i;
        if(!SetThreadGroupAffinity(self,&one,nullptr)||!LocalTopology(i,ids[i])){ok=false;break;}
    }
    if(!SetThreadGroupAffinity(self,&original,nullptr))ok=false;
    return ok?FirstSensor(ids.data(),n):-1;
}
struct Counters {
    unsigned count{};
    std::array<int64_t,Capacity> idle{},total{},kernelIdle{};
    bool paired{};
};
inline bool Read(Counters& out) noexcept {
    using Query=LONG(NTAPI*)(ULONG,PVOID,ULONG,PULONG);
    static auto query=reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtQuerySystemInformation"));
    if(!query)return false;
    struct Idle {int64_t idle,c1,c2,c3;ULONG transitions[4];};
    struct Perf {int64_t idle,kernel,user,dpc,interrupt;ULONG interrupts;};
    static_assert(sizeof(Idle)==48&&sizeof(Perf)==48);
    std::array<Idle,Capacity> idle;
    std::array<Perf,Capacity> perf;
    ULONG il{},pl{};
    if(query(42,idle.data(),sizeof(idle),&il)!=0||query(8,perf.data(),sizeof(perf),&pl)!=0||
       !il||il%sizeof(Idle)||pl%sizeof(Perf)||il>sizeof(idle)||pl>sizeof(perf)||
       il/sizeof(Idle)!=pl/sizeof(Perf))return false;
    out.count=il/sizeof(Idle);out.paired=true;
    for(unsigned i=0;i<out.count;++i){
        if(idle[i].idle<0||perf[i].kernel<0||perf[i].user<0||perf[i].kernel>INT64_MAX-perf[i].user)return false;
        out.kernelIdle[i]=perf[i].idle;out.idle[i]=idle[i].idle;out.total[i]=perf[i].kernel+perf[i].user;
    }
    return true;
}
struct Rate {
    Counters before{};int integer=-1;float load{};
    int Observe(const Counters& now,int lp) noexcept {
        if(lp<0||unsigned(lp)>=now.count||now.count>Capacity)return -1;
        if(!before.count||before.count!=now.count){before=now;integer=-1;load=0;return integer;}
        // A parked sibling must not veto a valid interval on the selected processor.
        const auto total=now.total[lp]-before.total[lp];auto idle=now.idle[lp]-before.idle[lp];
        if(total<0||idle<0){before=now;return integer=-1;}
        if(total<100000)return -1; // accumulate short intervals, never repeat a sample
        if(idle>total){
            // C-state and scheduler totals are read separately and have different
            // granularity. Use IdleTime from the same scheduler record as total.
            if(!now.paired||!before.paired||before.kernelIdle[lp]<0||
               now.kernelIdle[lp]<before.kernelIdle[lp]){before=now;return integer=-1;}
            idle=now.kernelIdle[lp]-before.kernelIdle[lp];
            if(idle>total){before=now;return integer=-1;}
        }
        load=100.f*(1.f-float(idle)/float(total));
        integer=static_cast<int>(load);before=now;return integer;
    }
};
struct Sampler {
    int index=-2;Rate rate{};
    void Reset() noexcept{*this=Sampler{};}
    int Update() noexcept{
        if(index==-2)index=SelectProcessor();
        Counters current{};
        return index<0?-1:Read(current)?rate.Observe(current,index):-1;
    }
};
}
