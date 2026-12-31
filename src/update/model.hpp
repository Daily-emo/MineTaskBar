#pragma once
#include "policy.hpp"
#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <atomic>
#include <compare>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tb::update {
struct Version {
    unsigned major{},minor{},patch{};
    auto operator<=>(const Version&) const = default;
};
inline constexpr Version current{1,0,2};
inline std::wstring versionText(Version v){
    return std::to_wstring(v.major)+L"."+std::to_wstring(v.minor)+L"."+std::to_wstring(v.patch);
}
inline std::wstring currentVersion(){return versionText(current);}
inline std::optional<Version> parseVersion(std::wstring_view text){
    if(text.size()<5||text.size()>17)return {};
    Version version{};
    for(auto* part:{&version.major,&version.minor,&version.patch}){
        const auto dot=text.find(L'.');
        const bool last=part==&version.patch;
        if((dot==text.npos)!=last)return {};
        const auto digits=text.substr(0,dot);
        if(digits.empty()||digits.size()>5||(digits.size()>1&&digits.front()==L'0'))return {};
        for(wchar_t c:digits){
            if(c<L'0'||c>L'9')return {};
            *part=*part*10+unsigned(c-L'0');
        }
        if(*part>65535)return {};
        if(!last)text.remove_prefix(dot+1);
    }
    return version;
}
struct Offer {Version version; std::uint64_t size{}; std::wstring sha256; std::wstring notes{};};
struct Job {
    const Tick checkDeadline;
    std::atomic_bool cancelled{};
    std::atomic_int percent{};
    explicit Job(Tick clicked=GetTickCount64()):checkDeadline(checkDeadlineFrom(clicked)){}
};
struct Error {std::wstring message;};
inline std::wstring sha256(std::span<const std::uint8_t> data){
    BCRYPT_ALG_HANDLE alg{};
    BCRYPT_HASH_HANDLE hash{};
    std::array<unsigned char,32> digest{};
    bool ok=data.size()<=MAXDWORD &&
        BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0 &&
        BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0)>=0 &&
        BCryptHashData(hash,const_cast<PUCHAR>(data.data()),ULONG(data.size()),0)>=0 &&
        BCryptFinishHash(hash,digest.data(),ULONG(digest.size()),0)>=0;
    if(hash)BCryptDestroyHash(hash);
    if(alg)BCryptCloseAlgorithmProvider(alg,0);
    if(!ok)throw Error{L"无法计算 SHA-256，已停止更新。"};
    const wchar_t digits[]=L"0123456789abcdef";
    std::wstring out;
    out.reserve(64);
    for(auto byte:digest){out+=digits[byte>>4];out+=digits[byte&15];}
    return out;
}
}
