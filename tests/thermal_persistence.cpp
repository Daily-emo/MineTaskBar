// Pure detector, snapshot and INI tests. All input and output is in memory.
#include "../src/storage/thermal_history.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
using namespace tb;
using thermal_history::Records;
using thermal_history::encode;
using thermal_history::decode;
using thermal_history::combine;
using enum tb::EpisodeKind;
unsigned checks{};
#define expect(...) do {if(!(__VA_ARGS__)){std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#__VA_ARGS__);std::exit(1);}++checks;}while(0)
const Episode high{1700000001,81.125,{},HighTemperature};
const Episode spread{1700000000,79.,22.5,CoreSpread};
const Records sample{high,spread};
const std::wstring tag=L"[TemperatureHistory]\r\n";
const std::wstring first=L"Event1=1700000001,81125,-,High";
const std::wstring second=L"Event2=1700000000,79000,22500,Spread";

void formatting(){
    Records rows=sample;std::wstring out=L"sentinel";
    expect(decode(L"",rows)&&rows.empty());
    expect(encode(L"",{},out)&&out.empty());
    const std::wstring plain=L"[TaskbarMonitor]\r\nRefreshMs=500\r\n; 用户注释";
    expect(encode(plain,{},out)&&out==plain);
    expect(encode(plain,sample,out)&&out==plain+L"\r\n"+tag+first+L"\r\n"+second+L"\r\n");
    expect(decode(out,rows)&&rows==sample);
    auto snapshot=out;
    expect(encode(out,sample,out)&&out==snapshot); // aliasing supported
    const std::wstring prefix=L"\ufeff[TaskbarMonitor]\nCustom=温度\n[ temperatureHISTORY ] ; old\n# keep\n"
                              L"EventColor=red\n  eVENT1  =  ";
    const std::wstring middle=L"  ; annotation\nFutureKey=keep;\n";
    const std::wstring suffix=L"\n[Other]\nEvent1=leave alone\n未知=保留";
    auto mixed=prefix+L"1700000001,81125,-,High"+middle+second+suffix;
    expect(decode(mixed,rows)&&rows==sample);
    expect(encode(mixed,rows,out)&&out==mixed);
    auto changed=sample;changed[0].peak=99.;
    expect(encode(mixed,changed,out)&&out==prefix+L"1700000001,99000,-,High"+middle+second+suffix);
    expect(encode(mixed,{high},out)&&out.find(L"Event2=")==out.npos&&out.ends_with(suffix.substr(1)));
    expect(decode(out,rows)&&rows==Records{high});
    expect(encode(mixed,{},out)&&out.find(L"; annotation")!=out.npos&&out.find(L"FutureKey=keep;")!=out.npos);
    expect(decode(out,rows)&&rows.empty());
    expect(encode(L"[TemperatureHistory]",sample,out)&&out==tag+first+L"\r\n"+second+L"\r\n");
    expect(encode(L"[TemperatureHistory]\n[Other]\nFoo=Bar",sample,out)&&
           out==L"[TemperatureHistory]\n"+first+L"\n"+second+L"\n[Other]\nFoo=Bar");
    const Records bounds{{1,80.001,0.,HighTemperature},{253402300799ULL,125.,145.,CoreSpread},
                         {9,61.875,20.001,CoreSpread},{8,81.,{},HighTemperature},{7,81.,{},HighTemperature}};
    expect(encode(L"",bounds,out)&&decode(out,rows)&&rows==bounds);
}

void invalid(){
    auto reject=[](const std::wstring& content){
        Records old=sample;std::wstring out=L"keep";
        expect(!decode(content,old)&&old==sample);
        expect(!encode(content,sample,out)&&out==L"keep");
    };
    for(auto bad:{L"",L"0,81000,-,High",L"-1,81000,-,High",L"1,+82000,-,High",L"1,80000,-,High",
                  L"253402300800,81000,-,High",L"18446744073709551617,81000,-,High",L"1,125001,0,High",
                  L"1,90000,110001,High",L"1,81000,nan,High",L"1,81000,-1,High",L"1,81000,,High",
                  L"1,81000,-,Unknown",L"1,81000,1,High,extra",L"1,81000,1",L"1,60000,-,Spread",
                  L"1,60000,20000,Spread",L"1,60000,20001,Spreadx",L"1,60000,20001.0,Spread"})
        reject(tag+L"Event1="+bad);
    reject(tag+first+L"\n"+first);
    reject(tag+second);
    reject(tag+first+L"\n[temperaturehistory]\n");
    reject(L"[TemperatureHistory");
    reject(L"[TemperatureHistory] trailing\n");
    reject(tag+L"Event0=1,82000,20000,High");
    reject(tag+L"Event01=1,82000,20000,High");
    reject(tag+L"Event1 missing delimiter");
    reject(tag+L"Event1=1,82000,20000,High"+std::wstring(1,L'\0'));
    std::wstring six=tag;
    for(int i=1;i<=6;++i)six+=L"Event"+std::to_wstring(i)+L"=1,90000,10000,High\n";
    reject(six);
    for(Episode row:Records{{0,80.1,{},HighTemperature},{1,79,{},HighTemperature},
                            {1,std::numeric_limits<double>::infinity(),{},HighTemperature},
                            {1,83,std::numeric_limits<double>::quiet_NaN(),HighTemperature},
                            {1,126,21,CoreSpread},{1,76,20,CoreSpread},{1,76,{},CoreSpread},
                            {1,81,0,static_cast<EpisodeKind>(7)}}){
        std::wstring out=L"unchanged";
        expect(!encode(L"",{row},out)&&out==L"unchanged");
    }
    std::wstring out=L"keep";expect(!encode(L"",Records(6,high),out)&&out==L"keep");
}
Temperature frame(unsigned seq,double hot,double cold){
    Temperature t{};t.status=TempStatus::Valid;t.sequence=seq;t.cpu=hot;t.count=2;t.cores={hot,cold};
    return t;
}
void episodes(){
    ThermalEvents events;
    auto send=[&](unsigned n,double hi,double lo,bool reset=false){events.update(frame(n,hi,lo),n*200,1700000000+n,reset);};
    send(1,80,60);expect(events.recent.empty());
    send(2,81,65);expect(events.high&&events.recent.size()==1&&events.recent[0].peak==81);
    send(3,83,61);expect(!events.largeSpread);
    send(4,85,60);expect(events.high&&events.largeSpread&&events.recent.size()==2);
    expect(events.recent[0]==Episode{1700000003,85,25,CoreSpread});
    expect(events.recent[1]==Episode{1700000002,85,25,HighTemperature});
    send(4,100,20);expect(events.recent[0].peak==85);
    Temperature missing{};missing.sequence=5;missing.status=TempStatus::Unavailable;
    events.update(missing,1000,1700000005);
    send(6,87,60);expect(events.recent.size()==2&&events.recent[0].peak==87&&events.recent[1].spread==27.);
    send(7,70,65);expect(!events.high&&!events.largeSpread);
    send(8,84,61);send(9,84,61,true);expect(events.recent.size()==3&&!events.largeSpread);
    send(10,85,62);expect(events.recent.size()==4&&events.recent.front().started==1700000009);
    for(unsigned n=11;n<=22;++n)send(n,89,n%2?80:60);
    expect(events.recent.size()==4); // isolated spread samples do not create events
    for(unsigned n=23;n<=35;++n)send(n,90,n%3?60:80);
    expect(events.recent.size()==5);
    for(auto& row:events.recent)expect(row.kind==CoreSpread);
    send(36,99,90);expect(events.high&&events.recent.size()==5&&events.recent.front().kind==CoreSpread);

    std::wstring data;Records saved;
    expect(encode(L"",events.recent,data)&&decode(data,saved)&&saved==events.recent);
    ThermalEvents fresh;auto previous=combine(fresh.recent,saved);
    expect(!fresh.high&&!fresh.largeSpread&&fresh.recent.empty()&&previous==saved);
    fresh.update(frame(1,82,65),400,1700000100);
    auto all=combine(fresh.recent,saved);
    expect(all.size()==5&&all.front()==fresh.recent.front()&&all[1]==saved[0]);
    expect(combine(fresh.recent,all)==all);
    expect(combine({high,high},sample)==Records{high,high,spread});
    expect(combine({},sample)==sample&&combine(sample,{})==sample&&combine(sample,sample)==sample);
}
}
int main(){
    formatting();invalid();episodes();
    std::printf("PASS %u thermal event, INI round-trip, validation, preservation and merge assertions.\n",checks);
}
