#pragma once
#include "source.hpp"
#include <optional>
#include <string>
#include <utility>

namespace tb {
// Only the temperature worker initializes and reads Source. The owner calls
// close() after the sampler has joined that worker. No additional thread,
// driver session, or lock is required.
template<class Source>
class DeferredTemperature final:public TemperatureSource {
    std::wstring directory_;
    std::optional<Source> source_;
    bool attempted_{},closed_{},clean_{true};
public:
    explicit DeferredTemperature(std::wstring directory):directory_(std::move(directory)){}
    Temperature read(std::uint64_t seq) noexcept override {
        if(!attempted_&&!closed_){
            attempted_=true;
            try{source_.emplace(directory_);}catch(...){}
        }
        if(source_&&!closed_)return source_->read(seq);
        Temperature t{};
        t.sequence=seq;t.status=TempStatus::Unavailable;
        return t;
    }
    bool close() noexcept{
        if(!closed_){
            closed_=true;
            if(source_)clean_=source_->close();
        }
        return clean_;
    }
};
}

