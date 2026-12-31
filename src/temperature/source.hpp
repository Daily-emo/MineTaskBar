#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
namespace tb {
enum class TempStatus { NotIntegrated, Valid, PermissionDenied, Unavailable };
struct Temperature { TempStatus status{TempStatus::NotIntegrated}; double cpu{}; std::array<double,256> cores{}; unsigned count{}; std::uint64_t sequence{}; };
struct TemperatureSource {
    virtual Temperature read(std::uint64_t sequence) noexcept = 0;
    // Hardware reads belong on the worker. Only an inert source can opt out.
    virtual bool needsWorker() const noexcept { return true; }
    virtual ~TemperatureSource()=default;
};
// The no-driver source used by unit tests and isolated verification. It reports
// "not integrated" and never fabricates a temperature.
struct PendingTemperature final: TemperatureSource {
    bool needsWorker() const noexcept override { return false; }
    Temperature read(std::uint64_t seq) noexcept override { Temperature t{};t.sequence=seq;return t; }
};
inline const wchar_t* temperatureStatus(TempStatus s){switch(s){case TempStatus::NotIntegrated:return L"未接入";case TempStatus::PermissionDenied:return L"权限不足";case TempStatus::Unavailable:return L"测温失败";default:return L"";}}
}
