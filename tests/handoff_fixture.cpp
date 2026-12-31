#ifndef MINE_UPDATE_FIXTURE
#error Build only with the isolated test harness
#endif
#include "../src/update/controller.hpp"

namespace {
using namespace tb::update;

std::wstring env(const wchar_t* key){
    std::wstring s(32768,L'\0');
    const auto n=GetEnvironmentVariableW(key,s.data(),DWORD(s.size()));
    if(!n||n>=s.size())throw Error{L"缺少测试环境。"};
    s.resize(n);return s;
}
void mark(const std::wstring& name,std::wstring text={}){
    std::wstring payload=std::to_wstring(GetCurrentProcessId())+L"\n"+text;
    saveNew(name,{reinterpret_cast<const std::uint8_t*>(payload.data()),payload.size()*sizeof(wchar_t)});
}
// Only replace transport. Validation, staging, process handoff, installation
// and the startup acknowledgement use the production implementations.
struct FixtureService : ReleaseService {
    struct Trace {
        std::atomic_uint queries{},fetches{},handoffs{};
        std::wstring id;
    };
    std::shared_ptr<Trace> trace=std::make_shared<Trace>();
    std::wstring dir;
    Offer candidate;
    Offer query(Job&) const {
        ++trace->queries;
        return candidate;
    }
    auto fetch(const Offer& offer,Job& job) const {
        if(offer.version!=candidate.version||offer.sha256!=candidate.sha256)
            throw Error{L"下载版本错误。"};
        ++trace->fetches;
        auto bytes=readImage(readLock(dir+L"fixture-next.bin"));
        job.percent=100;
        return bytes;
    }
    void handoff(Plan& plan) const {
        ++trace->handoffs;
        ReleaseService::handoff(plan);
        trace->id=plan.paths.id;
    }
};

int manual(const std::wstring& dir,const Offer& expected,std::wstring_view scenario){
    auto wake=std::make_shared<tb::background::Signal>();
    FixtureService service;
    service.dir=dir;service.candidate=expected;
    if(scenario==L"manual-current")service.candidate.version=current;
    if(scenario==L"manual-invalid")service.candidate.sha256[0]=expected.sha256[0]==L'0'?L'1':L'0';
    Coordinator<FixtureService> ctl{wake,service};
    const auto start=GetTickCount64();
    if(ctl.poll(start)||ctl.phase()!=Phase::Idle||service.trace->queries)return 90;
    ctl.check(start);ctl.check(start);
    const auto until=start+20000;
    while(!ctl.committed()&&ctl.phase()!=Phase::Current&&ctl.phase()!=Phase::Failed){
        if(GetTickCount64()>until)throw Error{L"手动更新夹具超时。"};
        ctl.poll(GetTickCount64());
        if(!ctl.committed())WaitForSingleObject(wake->Handle(),5);
    }
    if(service.trace->queries!=1)return 91;
    if(scenario!=L"manual"){
        const bool currentOnly=scenario==L"manual-current";
        if(ctl.phase()!=(currentOnly?Phase::Current:Phase::Failed)||ctl.committed()||
           service.trace->fetches!=unsigned(!currentOnly)||service.trace->handoffs)return 92;
        mark(dir+L"rejected.result",std::wstring(scenario));
        return 0;
    }
    if(ctl.phase()==Phase::Failed)throw Error{ctl.message()};
    if(!ctl.committed()||service.trace->fetches!=1||service.trace->handoffs!=1)return 93;
    const auto paths=Paths::fromSelf(service.trace->id);
    if(!hasDigest(paths.app,env(L"MINE_HANDOFF_TEST_OLD"))||!hasDigest(paths.stage,expected.sha256))return 94;
    mark(dir+L"parent.ready",paths.id);
    return committedExit;
}

int fixture(std::wstring_view args){
    const auto host=imagePath();
    auto slash=host.rfind(L'\\');
    if(slash==host.npos||!equalPath(host.substr(0,slash),env(L"MINE_HANDOFF_TEST_DIR")))return 80;
    const auto dir=host.substr(0,slash+1);
    const auto scenario=env(L"MINE_HANDOFF_TEST_MODE");
    const Version target=scenario==L"minor"?Version{current.major,current.minor+1,0}:
                                             Version{current.major,current.minor,current.patch+1};
    if(args.starts_with(applyFlag)){
        const auto payload=args.substr(std::wstring_view(applyFlag).size());
        auto tokens=payload;
        if(!isHex(token(tokens),32)||token(tokens)!=versionText(target)||
           token(tokens)!=env(L"MINE_HANDOFF_TEST_NEW"))return 81;
        const auto code=apply(payload);
        mark(dir+L"worker.result",std::to_wstring(code));
        return code;
    }
    if(!equalPath(host,dir+appFile))return 82;
    auto bytes=readImage(readLock(host));
    const auto digest=sha256(bytes);
    const bool newer=digest==env(L"MINE_HANDOFF_TEST_NEW");
    if(!newer&&digest!=env(L"MINE_HANDOFF_TEST_OLD"))return 83;
    verifyImage(host,bytes,Offer{newer?target:current,bytes.size(),digest});
    if(args.starts_with(finishFlag)){
        auto resume=Resume::accept(args.substr(std::wstring_view(finishFlag).size()));
        if(newer&&scenario==L"child-fail"){
            mark(dir+L"new.refused");
            return 84;
        }
        resume.running();
        mark(dir+L"running.result",versionText(newer?target:current));
        return 0;
    }
    if(args!=L"--handoff-fixture"||newer)return 85;
    auto next=readImage(readLock(dir+L"fixture-next.bin"));
    Offer offer{target,next.size(),env(L"MINE_HANDOFF_TEST_NEW"),L"离线模拟更新说明"};
    if(sha256(next)!=offer.sha256)return 86;
    if(scenario==L"manual"||scenario==L"manual-current"||scenario==L"manual-invalid")
        return manual(dir,offer,scenario);
    if(scenario==L"bad-version"||scenario==L"bad-size"||scenario==L"same"||
       scenario==L"older"||scenario==L"padding"){
        if(scenario==L"bad-version")++offer.version.patch;
        if(scenario==L"bad-size")++offer.size;
        if(scenario==L"same")offer.version=current;
        if(scenario==L"older")offer.version={0,65535,65535};
        try{auto unexpected=prepare(offer,next);}
        catch(const Error&){mark(dir+L"rejected.result",scenario);return 0;}
        return 87;
    }
    if(scenario!=L"success"&&scenario!=L"minor"&&scenario!=L"cancel"&&scenario!=L"missing"&&
       scenario!=L"parent-abort"&&scenario!=L"locked"&&scenario!=L"child-fail"&&
       scenario!=L"changed-stage"&&scenario!=L"busy-helper")return 88;
    auto plan=prepare(offer,next);
    const auto& p=plan->paths;
    if(scenario==L"cancel"){
        const auto id=p.id;
        plan.reset();
        mark(dir+L"parent.ready",id);
        return 42;
    }
    if(scenario==L"changed-stage"||scenario==L"busy-helper"){
        const bool stage=scenario==L"changed-stage";
        if(stage&&!removeOwned(p.stage,offer.sha256))return 95;
        constexpr std::array<std::uint8_t,4> sentinel{'t','e','s','t'};
        saveNew(stage?p.stage:p.worker,sentinel);
        try{begin(*plan);}
        catch(const Error&){mark(dir+L"rejected.result",scenario);return 0;}
        return 96;
    }
    begin(*plan);
    mark(dir+L"parent.ready",p.id);
    if(!hasDigest(host,digest)||!hasDigest(p.stage,offer.sha256))return 97;
    if(scenario==L"missing"&&!removeOwned(p.stage,offer.sha256))return 98;
    return scenario==L"parent-abort"?43:committedExit;
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR arg,int){
    try{return fixture(arg?arg:L"");}
    catch(const tb::update::Error& e){
        try{mark(L"failure-"+std::to_wstring(GetCurrentProcessId())+L".txt",e.message);}catch(...){}
        return 87;
    }catch(...){return 88;}
}
