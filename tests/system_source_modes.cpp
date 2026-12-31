// Optional read-only Windows smoke test. No HAWK initialization, no network
// request, no single-instance controller or access to the user's traffic file.
#include "../src/sampling/system_source.hpp"
#include <cstdio>
#include <cmath>
#include <thread>
using namespace std::chrono_literals;
int main(){
    tb::sampling::SystemSource source;
    unsigned sequence=0;
    for(auto hardware:{true,false,true}){
        source.prime(hardware);
        unsigned cpu=0,memory=0,frequency=0,network=0;
        for(int i=0;i<6;i++){
            std::this_thread::sleep_for(200ms);
            auto f=source.read(++sequence,false,hardware);
            if(f.cpu&&std::isfinite(*f.cpu)&&*f.cpu>=0&&*f.cpu<=100)++cpu;
            if(f.ram&&std::isfinite(*f.ram)&&*f.ram>=0&&*f.ram<=100)++memory;
            if(f.ghz&&std::isfinite(*f.ghz)&&*f.ghz>0)++frequency;
            if(f.traffic.valid)++network;
        }
        std::printf("mode=%s: CPU=%u/6 RAM=%u/6 GHz=%u/6 NIC=%u/6\n",
                    hardware?"hardware":"total",cpu,memory,frequency,network);
        if(!cpu||!memory||!frequency)return 1;
    }
    return 0;
}

