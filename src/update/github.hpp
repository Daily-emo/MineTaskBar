#pragma once
#include "model.hpp"
#include <windows.h>
#include <winhttp.h>
#include <array>
#include <cstdint>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tb::update {
namespace github {
using Text = std::wstring_view;
using Bytes = std::vector<std::uint8_t>;
inline constexpr std::size_t MaxImage = 32u * 1024 * 1024, MaxManifest = 64u * 1024;
inline constexpr Text Repo = L"/Daily-emo/MineTaskBar";
inline constexpr Text ReleaseTag = L"/Daily-emo/MineTaskBar/releases/tag/v";

inline Version releaseVersion(Text location) {
    constexpr Text origin = L"https://github.com";
    if (location.starts_with(origin)) location.remove_prefix(origin.size());
    if (!location.starts_with(ReleaseTag)) throw Error{L"GitHub 返回了未知的发布地址"};
    location.remove_prefix(ReleaseTag.size());
    auto version = parseVersion(location);
    if (!version || versionText(*version) != location) throw Error{L"发布版本号格式无效"};
    return *version;
}

template<class T> inline bool validDigest(std::basic_string_view<T> value) {
    if (value.size() != 64) return false;
    for (auto c : value) if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f')) return false;
    return true;
}

inline unsigned metadataNumber(std::string_view value, unsigned maximum) {
    if (value.empty() || value.front()=='0') throw Error{L"更新清单中的数字无效"};
    unsigned n=0;
    for (char c : value) {
        if (c<'0' || c>'9' || n>(maximum-unsigned(c-'0'))/10)
            throw Error{L"更新清单中的数字超出范围或格式无效"};
        n=n*10+unsigned(c-'0');
    }
    return n;
}
inline std::wstring releaseNotes(std::string_view value) {
    // The WinUI limit is measured in UTF-16 code units, including surrogate pairs.
    wchar_t text[160];
    if (value.empty() || value.size()>3*std::size(text)) throw Error{L"更新说明为空或过长"};
    const int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),int(value.size()),
                                    text,int(std::size(text)));
    if (!n) throw Error{L"更新说明过长或 UTF-8 编码无效"};
    bool nonblank=false;
    for (int i=0;i<n;++i) {
        const auto c=text[i];
        if (c<0x20 || (c>=0x7f && c<=0x9f) || (c>=0x2028 && c<=0x202e) ||
            (c>=0x2066 && c<=0x2069) || c==0xfeff)
            throw Error{L"更新说明中包含无效的换行或控制字符"};
        if (c!=L' ' && c!=0xa0 && c!=0x3000) nonblank=true;
    }
    if (!nonblank) throw Error{L"更新说明不能为空"};
    return {text,std::size_t(n)};
}

// Only the release tag supplies the version. Digest records may be followed
// by a positive size and a single, final line of release notes.
inline Offer parseManifest(Version tag, std::string_view body) {
    if (body.size() > MaxManifest) throw Error{L"校验清单过大"};
    if (tag.major>65535 || tag.minor>65535 || tag.patch>65535)
        throw Error{L"无效的公开版本号"};
    Offer offer{tag,0,{}};
    constexpr std::string_view size="# size=", notes="# notes=";
    while (!body.empty()) {
        auto end = body.find('\n');
        auto line = body.substr(0, end);
        body.remove_prefix(end == body.npos ? body.size() : end + 1);
        if (end!=body.npos && line.ends_with('\r')) line.remove_suffix(1);
        if (line.find_first_of("\0\r",0,2)!=line.npos) throw Error{L"校验清单包含无效字符"};
        if (line.empty()) continue;
        if (line.front()=='#') {
            if (offer.sha256.empty()) throw Error{L"校验清单缺少程序记录"};
            if (!offer.size && line.starts_with(size)) {
                offer.size=metadataNumber(line.substr(size.size()),unsigned(MaxImage));
            } else if (line.starts_with(notes) && body.empty()) {
                offer.notes=releaseNotes(line.substr(notes.size()));
            } else throw Error{L"更新清单字段重复、顺序或格式无效"};
            continue;
        }
        if (offer.size || line.size() <= 66 || !validDigest(line.substr(0,64)) || line.substr(64,2) != "  ")
            throw Error{L"校验清单格式无效"};
        if (line.substr(66) != "TaskbarMonitor.exe") continue;
        if (!offer.sha256.empty()) throw Error{L"校验清单包含重复的程序记录"};
        offer.sha256.assign(line.begin(),line.begin()+64);
    }
    if (offer.sha256.empty()) throw Error{L"校验清单缺少 TaskbarMonitor.exe"};
    return offer;
}

// The repository and the requested tag determine every URL except the
// short-lived GitHub release asset URL. Keep its signed query intact.
struct Target { std::wstring host, path; };
inline Target assetTarget(Text location) {
    constexpr Text secure = L"https://";
    if (!location.starts_with(secure) || location.size() > 16384)
        throw Error{L"下载地址无效"};
    location.remove_prefix(secure.size());
    const auto slash = location.find(L'/');
    const auto host = location.substr(0,slash);
    if (slash == Text::npos || (host != L"release-assets.githubusercontent.com" &&
                                 host != L"objects.githubusercontent.com"))
        throw Error{L"已拒绝非 GitHub 发布资源地址"};
    auto path = location.substr(slash);
    auto file = path.substr(0,path.find(L'?'));
    constexpr Text prefix = L"/github-production-release-asset/";
    if (!file.starts_with(prefix) || file.size() == prefix.size() || file.find(L"//") != Text::npos ||
        file.find_first_of(L".%") != Text::npos) throw Error{L"发布资源路径无效"};
    for (auto c : path)
        if (c <= 32 || c >= 127 || c == L'\\' || c == L'#') throw Error{L"下载地址中存在无效字符"};
    return {std::wstring(host),std::wstring(path)};
}

inline std::size_t checkedLength(Text value, std::size_t maximum) {
    std::size_t n = 0;
    for (auto c : value) {
        if (c < L'0' || c > L'9') throw Error{L"服务器返回的数据长度无效"};
        n = n * 10 + (c - L'0');
        if (n > maximum) throw Error{L"下载内容超出大小限制"};
    }
    if (!n) throw Error{L"服务器没有返回数据"};
    return n;
}

enum class Kind { Latest, Manifest, Image };
inline constexpr wchar_t checkTimeout[]=L"检查更新超时（5 秒），请重试。";
inline constexpr wchar_t transferTimeout[]=L"下载连接超时，请重试。";
inline void requireActive(const Job& job){
    if(job.cancelled.load())throw Error{L"已取消更新"};
}
inline int remainingCheck(const Job& job,Tick now=GetTickCount64()){
    requireActive(job);
    if(now>=job.checkDeadline)throw Error{checkTimeout};
    const auto left=job.checkDeadline-now;
    return int(left<checkBudgetMs?left:checkBudgetMs);
}
inline int operationTimeout(const Job& job,Kind kind,Tick now=GetTickCount64()){
    if(kind==Kind::Latest)return remainingCheck(job,now);
    requireActive(job);
    return transferIoTimeoutMs;
}
[[noreturn]] inline void failure(Kind kind) {
    auto code = GetLastError();
    if (code == ERROR_WINHTTP_TIMEOUT) throw Error{kind==Kind::Latest?checkTimeout:transferTimeout};
    if (code == ERROR_WINHTTP_SECURE_FAILURE) throw Error{L"GitHub 安全连接验证失败"};
    throw Error{L"无法连接 GitHub（" + std::to_wstring(code) + L"）"};
}
// WinHTTP applies the receive timeout to each read. Slow, active transfers
// can keep receiving data long after the version lookup deadline has passed.
inline void setTimeouts(HINTERNET handle,const Job& job,Kind kind){
    const int ms=operationTimeout(job,kind);
    if(!WinHttpSetTimeouts(handle,ms,ms,ms,ms))failure(kind);
}
struct Internet {
    HINTERNET h;
    Kind kind;
    Internet(HINTERNET handle,Kind purpose) : h(handle),kind(purpose) { if (!h) failure(kind); }
    Internet(const Internet&) = delete;
    Internet& operator=(const Internet&) = delete;
    ~Internet() { WinHttpCloseHandle(h); }
    void set(DWORD option, DWORD v) const {
        if (!WinHttpSetOption(h,option,&v,sizeof(v))) failure(kind);
    }
};

inline std::wstring header(HINTERNET request, DWORD name,Kind kind) {
    DWORD bytes=0, index=0;
    if (WinHttpQueryHeaders(request,name,nullptr,nullptr,&bytes,&index))
        throw Error{L"响应头无效"};
    if (GetLastError() == ERROR_WINHTTP_HEADER_NOT_FOUND) return {};
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || bytes < sizeof(wchar_t) ||
        bytes > 16385 * sizeof(wchar_t) || bytes % sizeof(wchar_t)) throw Error{L"响应头无效或过长"};
    std::wstring value(bytes/sizeof(wchar_t),L'\0');
    index=0;
    if (!WinHttpQueryHeaders(request,name,nullptr,value.data(),&bytes,&index)) failure(kind);
    value.resize(bytes/sizeof(wchar_t));
    if (value.empty() || value.find(L'\0') != value.npos) throw Error{L"响应头无效"};
    bytes=0;
    if (WinHttpQueryHeaders(request,name,nullptr,nullptr,&bytes,&index) ||
        GetLastError() != ERROR_WINHTTP_HEADER_NOT_FOUND) throw Error{L"响应头重复或格式无效"};
    return value;
}

struct Session {
    Kind kind;
    Internet session;
    explicit Session(Kind purpose):kind(purpose),session(WinHttpOpen((L"MineTaskBar/"+currentVersion()+L" (update)").c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                 WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0),kind){
        session.set(WINHTTP_OPTION_CONNECT_RETRIES,1);
        session.set(WINHTTP_OPTION_SECURE_PROTOCOLS,WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 |
                                                    WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3);
    }
    Bytes get(Job& job, Target target,
              Version* tag=nullptr, std::uint64_t expected=0) const {
        const bool image = kind == Kind::Image;
        const auto limit = image ? MaxImage : MaxManifest;
        for (unsigned redirects=0;;++redirects) {
            setTimeouts(session.h,job,kind);
            Internet connection(WinHttpConnect(session.h,target.host.c_str(),INTERNET_DEFAULT_HTTPS_PORT,0),kind);
            operationTimeout(job,kind);
            Internet request(WinHttpOpenRequest(connection.h,L"GET",target.path.c_str(),nullptr,
                WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,
                WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH | WINHTTP_FLAG_ESCAPE_DISABLE_QUERY),kind);
            request.set(WINHTTP_OPTION_DISABLE_FEATURE,WINHTTP_DISABLE_COOKIES |
                WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION);
            request.set(WINHTTP_OPTION_AUTOLOGON_POLICY,WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH);
            setTimeouts(request.h,job,kind);
            if (!WinHttpSendRequest(request.h,L"Accept-Encoding: identity\r\n",DWORD(-1),
                    WINHTTP_NO_REQUEST_DATA,0,0,0)) failure(kind);
            if(kind==Kind::Latest)setTimeouts(request.h,job,kind);
            else requireActive(job);
            if (!WinHttpReceiveResponse(request.h,nullptr)) failure(kind);
            operationTimeout(job,kind);
            DWORD status=0, length=sizeof(status);
            if (!WinHttpQueryHeaders(request.h,WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                     nullptr,&status,&length,nullptr)) failure(kind);
            if (status==301 || status==302 || status==303 || status==307 || status==308) {
                auto location=header(request.h,WINHTTP_QUERY_LOCATION,kind);
                if (kind==Kind::Latest && tag) { *tag=releaseVersion(location); return {}; }
                if (!image || redirects>=3) throw Error{L"GitHub 下载重定向异常"};
                target=assetTarget(location);
                continue;
            }
            if (status!=200) throw Error{L"GitHub 请求失败（HTTP " + std::to_wstring(status) + L"）"};
            if (kind==Kind::Latest) throw Error{L"未能识别 GitHub 最新正式版"};
            const auto encoding=header(request.h,WINHTTP_QUERY_CONTENT_ENCODING,kind);
            if (!encoding.empty() && encoding!=L"identity") throw Error{L"服务器返回了未知编码"};
            const auto size=header(request.h,WINHTTP_QUERY_CONTENT_LENGTH,kind);
            const std::size_t declared=size.empty()?0:checkedLength(size,limit);
            if (declared && expected && declared!=expected) throw Error{L"发布文件大小与预期不符"};
            const std::size_t wanted=declared?declared:std::size_t(expected);
            Bytes result;
            result.reserve(wanted);
            std::array<std::uint8_t,16384> chunk;
            for (;;) {
                requireActive(job);
                DWORD n=0;
                if (!WinHttpReadData(request.h,chunk.data(),DWORD(chunk.size()),&n)) failure(kind);
                if (!n) break;
                if (n > (wanted?wanted:limit) - result.size()) throw Error{L"下载内容超出预期大小"};
                result.insert(result.end(),chunk.data(),chunk.data()+n);
                if (image && wanted) job.percent.store(int(99*result.size()/wanted));
            }
            operationTimeout(job,kind);
            if (result.empty() || (wanted && result.size()!=wanted)) throw Error{L"下载不完整，请重试"};
            return result;
        }
    }
};
} // namespace github

// Resolve just the tag. A current or older release never needs its manifest.
inline Version latestVersion(Job& job) {
    github::remainingCheck(job);
    github::Session session(github::Kind::Latest);
    Version version{};
    session.get(job,{L"github.com",std::wstring(github::Repo)+L"/releases/latest"},&version);
    github::remainingCheck(job);
    return version;
}

inline Offer releaseManifest(Version version, Job& job) {
    github::requireActive(job);
    const auto v=versionText(version);
    if(!parseVersion(v))throw Error{L"发布版本无效"};
    github::Session session(github::Kind::Manifest);
    const auto manifest=session.get(job,{L"raw.githubusercontent.com",
        std::wstring(github::Repo)+L"/v"+v+L"/docs/SHA256SUMS-"+v+L".txt"});
    return github::parseManifest(version,{reinterpret_cast<const char*>(manifest.data()),manifest.size()});
}

inline std::vector<std::uint8_t> download(const Offer& offer, Job& job) {
    github::requireActive(job);
    job.percent.store(0);
    const auto v=versionText(offer.version);
    if (!parseVersion(v) || !github::validDigest(std::wstring_view(offer.sha256)) ||
        offer.size > github::MaxImage) throw Error{L"更新信息无效"};
    github::Session session(github::Kind::Image);
    auto bytes=session.get(job,{L"github.com",
        std::wstring(github::Repo)+L"/releases/download/v"+v+L"/TaskbarMonitor.exe"},nullptr,offer.size);
    github::requireActive(job);
    job.percent.store(100);
    return bytes;
}
} // namespace tb::update
