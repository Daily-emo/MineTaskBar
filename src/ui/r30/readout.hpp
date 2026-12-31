#pragma once
#include "../../core/model.hpp"

namespace taskbar {
// Presentation cache only. Raw snapshots and trend rings never receive held values.
struct Reading {
    static constexpr tb::u64 ttl=2100;
    std::optional<double> good;
    tb::u64 stamp{};
    bool held{};
    static constexpr tb::u64 late=1250; // longer than the longest refresh option
    void observe(std::optional<double> sample,tb::u64 at,tb::u64 now){
        if(sample&&std::isfinite(*sample)&&now>=at&&now-at<ttl){
            good=sample;stamp=at;held=now-at>=late;
        }else{
            held=good&&now>=stamp&&now-stamp<ttl;
            if(!held)good.reset();
        }
    }
    std::wstring format(bool frequency,bool compact=false) const{
        // An empty numeric field is a presentation detail, never a sample.
        if(!good||held)return frequency?L"0.00 GHz":compact?L"00 %":L"00%";
        wchar_t value[32]{};
        swprintf(value,32,frequency?L"%.2f GHz":L"%.0f %%",*good);
        return value;
    }
};
struct Readout {
    Reading cpu,ram,ghz;
    tb::u64 latest{},started{},switching{};
    bool expired{};
    void observe(const tb::Snapshot& v,tb::u64 now){
        if(!started)started=now;
        latest=v.at;expired=now<v.at||now-v.at>=Reading::ttl;
        cpu.observe(v.cpu,v.at,now);if(cpu.good)switching=0;ram.observe(v.ram,v.at,now);ghz.observe(v.ghz,v.at,now);
    }
    // The UI wakes for the next actual presentation transition, not a
    // fixed polling interval. The sampling worker wakes it for new values.
    std::optional<tb::u64> nextTransition() const noexcept{
        std::optional<tb::u64> next;
        auto due=[&](tb::u64 t){if(!next||t<*next)next=t;};
        if(!expired&&latest)due(latest+Reading::ttl);
        if(switching)due(switching+1200);
        for(auto p:{&cpu,&ram,&ghz})
            if(p->good)due(p->stamp+(p->held?Reading::ttl:Reading::late));
        return next;
    }
    bool age(tb::u64 now){
        bool dirty=false;
        if(!expired&&now>=latest&&now-latest>=Reading::ttl){expired=true;dirty=true;}
        if(switching&&now>=switching&&now-switching>=1200){switching=0;dirty=true;}
        for(auto p:{&cpu,&ram,&ghz})if(p->good&&now>=p->stamp){
            if(now-p->stamp>=Reading::ttl){*p={};dirty=true;}
            else if(!p->held&&now-p->stamp>=Reading::late){p->held=true;dirty=true;}
        }
        return dirty;
    }
    bool showsTemperature(const tb::TempFrameView& view) const noexcept{
        return !expired && view.state==tb::TempViewState::Fresh &&
               view.celsius && std::isfinite(*view.celsius);
    }
    bool temperatureHot(const tb::TempFrameView& view) const noexcept{
        return showsTemperature(view) && *view.celsius>85.0;
    }
    std::wstring temperature(const tb::TempFrameView& view,bool compact) const{
        switch(view.state){
            case tb::TempViewState::PermissionDenied:return L"权限不足";
            case tb::TempViewState::NotIntegrated:return L"未接入";
            case tb::TempViewState::Unavailable:return L"测温失败";
            default:break;
        }
        if(!showsTemperature(view))
            return compact?L"CPU: 00 °C":L"00°C";
        wchar_t value[32]{};
        swprintf(value,32,compact?L"CPU: %02.0f °C":L"%.0f °C",*view.celsius);
        return value;
    }
};
}
