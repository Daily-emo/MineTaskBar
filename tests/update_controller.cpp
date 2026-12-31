#include "../src/update/controller.hpp"
#include <cstdio>
#include <string_view>

namespace {
using namespace tb::update;
constexpr Tick start=100000;
constexpr Version next{current.major,current.minor,current.patch+1};
unsigned checks{};
struct Failure {};
void require(bool ok,const char* label,int line){
    ++checks;
    if(!ok){std::fprintf(stderr,"FAIL line %d: %s\n",line,label);throw Failure{};}
}
#define REQUIRE(...) require(bool(__VA_ARGS__),#__VA_ARGS__,__LINE__)

enum class Step{None,Query,Fetch,Verify,Handoff,Empty};
struct State {
    std::atomic<Tick> now{start};
    std::atomic<Step> hold{},entered{},fault{};
    std::atomic_uint calls[5]{};
    std::atomic_uint plans{},released{};
    std::atomic_bool resume{},acknowledged{},onUi{};
    std::atomic<Tick> queryDeadline{};
    std::atomic_int requestedProgress{},publishedProgress{};
    Tick queryCost{},fetchCost{};
    Version remote{next};
    const DWORD ui=GetCurrentThreadId();
    void step(Step which,Job* job=nullptr){
        if(ui==GetCurrentThreadId())onUi=true;
        ++calls[unsigned(which)];
        entered=which;
        if(hold==which){
            const auto limit=GetTickCount64()+10000;
            while(!resume.load()&&GetTickCount64()<limit){
                if(which==Step::Fetch&&job){
                    const int pct=requestedProgress.load();
                    if(pct && pct!=publishedProgress){
                        job->percent=pct;
                        publishedProgress=pct;
                    }
                }
                Sleep(1);
            }
            if(!resume)throw Error{L"测试等待超时"};
        }
        if(job&&job->cancelled)acknowledged=true;
        if(fault==which)throw Error{L"模拟失败"};
    }
    unsigned count(Step step)const{return calls[unsigned(step)].load();}
};
struct Fake {
    struct Plan {
        std::shared_ptr<State> state;
        explicit Plan(std::shared_ptr<State> x):state(std::move(x)){++state->plans;}
        ~Plan(){if(GetCurrentThreadId()==state->ui)state->onUi=true;++state->released;}
    };
    std::shared_ptr<State> s;
    Tick now() const{return s->now.load();}
    Offer query(Job& job)const{
        s->queryDeadline=job.checkDeadline;
        s->step(Step::Query,&job);
        s->now+=s->queryCost;
        return {s->remote,8,std::wstring(64,L'a')};
    }
    std::vector<std::uint8_t> fetch(const Offer&,Job& job)const{
        job.percent=37;
        s->step(Step::Fetch,&job);
        s->now+=s->fetchCost;
        return std::vector<std::uint8_t>(8,5);
    }
    auto verify(const Offer&,const std::vector<std::uint8_t>&)const{
        auto plan=std::make_unique<Plan>(s);
        s->step(Step::Verify);
        if(s->fault==Step::Empty)plan.reset();
        return plan;
    }
    void handoff(Plan&)const{s->step(Step::Handoff);}
};
template<class Predicate> void await(Predicate predicate){
    const auto limit=GetTickCount64()+5000;
    while(!predicate()){
        if(GetTickCount64()>=limit)throw Failure{};
        Sleep(1);
    }
}
struct Rig {
    Signal wake=std::make_shared<tb::background::Signal>();
    std::shared_ptr<State> s=std::make_shared<State>();
    Coordinator<Fake> c{wake,Fake{s}};
    ~Rig(){s->resume=true;}
    void click(){c.check(s->now);REQUIRE(c.phase()==Phase::Checking);}
    void entered(Step n){await([&]{return s->entered==n;});c.poll(s->now);}
    void complete(Phase p){
        await([&]{c.poll(s->now);return !c.nextWake(s->now)&&c.phase()==p&&
            (p!=Phase::Installing||c.committed());});
    }
    void drained(){await([&]{return s.use_count()==2;});}
};

void manual(){
    REQUIRE(currentVersion()==versionText(current)&&parseVersion(currentVersion())==current);
    REQUIRE(!parseVersion(L"1.0.1.0")&&parseVersion(L"1.10.1")>parseVersion(L"1.2.19"));
    for(Version remote:{Version{},current}){
        Rig r;r.s->remote=remote;
        REQUIRE(r.c.phase()==Phase::Idle&&!r.c.nextWake(start));
        REQUIRE(!r.c.poll(start+86400000)&&r.s->count(Step::Query)==0);
        r.click();r.complete(Phase::Current);
        REQUIRE(!r.c.committed()&&!r.s->count(Step::Fetch)&&!r.s->count(Step::Verify));
        REQUIRE(r.c.message().find(versionText(remote))!=std::wstring::npos);
        REQUIRE(!r.c.poll(start+86400000)&&!r.c.nextWake(start+86400000));
    }
    Rig r;r.s->hold=Step::Fetch;r.s->queryCost=3123;
    r.click();r.entered(Step::Fetch);
    REQUIRE(r.c.phase()==Phase::Downloading&&r.c.percent()==37);
    REQUIRE(r.s->queryDeadline==start+5000);
    REQUIRE(r.c.nextWake(start+3123)==start+3223&&r.c.nextWake(start+4999)==start+5099);
    for(int i=0;i<50;++i)r.c.check(start+3200);
    r.s->resume=true;r.complete(Phase::Installing);
    REQUIRE(r.c.committed()&&r.c.percent()==100&&!r.s->onUi);
    for(auto step:{Step::Query,Step::Fetch,Step::Verify,Step::Handoff})REQUIRE(r.s->count(step)==1);
    r.c.check(start+60000);r.c.cancel();
    REQUIRE(r.c.committed()&&!r.c.nextWake(start+60000)&&r.s->count(Step::Query)==1);
}

void deadlines(){
    {
        Rig r;r.s->hold=Step::Query;r.click();r.entered(Step::Query);
        REQUIRE(!r.c.poll(start+4999)&&r.c.phase()==Phase::Checking);
        REQUIRE(r.c.nextWake(start+4999)==start+5000);
        REQUIRE(r.c.nextWake(start+5000)==start+5000);
        const auto before=GetTickCount64();
        REQUIRE(r.c.poll(start+5000)&&r.c.phase()==Phase::Failed);
        REQUIRE(GetTickCount64()-before<200&&r.c.message().find(L"5")!=std::wstring::npos);
        REQUIRE(!r.c.nextWake(start+5001));
        r.s->resume=true;r.drained();
        REQUIRE(r.s->acknowledged&&!r.c.committed()&&!r.s->count(Step::Fetch)&&
                !r.s->count(Step::Verify)&&!r.s->count(Step::Handoff));
        REQUIRE(!r.c.poll(start+60000)&&r.c.phase()==Phase::Failed);
    }
    for(auto cost:{5000u,5001u,30000u}){
        // Keep the UI clock below the boundary so only the worker can reject
        // a late reply, including one that says the program is already current.
        Rig r;r.s->queryCost=cost;
        if(cost==5001)r.s->remote=current;
        r.click();
        await([&]{r.c.poll(start+4999);return r.c.phase()==Phase::Failed;});
        REQUIRE(r.s->queryDeadline==start+5000&&r.s->count(Step::Query)==1);
        REQUIRE(!r.c.committed()&&!r.s->count(Step::Fetch)&&
                !r.s->count(Step::Verify)&&!r.s->count(Step::Handoff));
        REQUIRE(!r.c.nextWake(r.s->now));
    }
    {
        Rig r;r.s->queryCost=4999;r.s->remote=current;
        r.click();r.complete(Phase::Current);
        REQUIRE(!r.s->count(Step::Fetch)&&!r.c.committed());
    }
    {
        // A 4.9 second check leaves the entire transfer independent of the
        // check timer. This also exercises the worker after fetch returns.
        Rig r;r.s->queryCost=4900;r.s->fetchCost=30000;
        r.click();r.complete(Phase::Installing);
        REQUIRE(r.s->now==start+34900&&r.c.committed()&&r.c.percent()==100);
        for(auto step:{Step::Query,Step::Fetch,Step::Verify,Step::Handoff})REQUIRE(r.s->count(step)==1);
    }
    {
        // The worker crossed to Downloading at 4999 ms, but the UI has not
        // seen it yet. A delayed poll must inspect the real worker stage.
        Rig r;r.s->queryCost=4999;r.s->hold=Step::Fetch;r.click();
        await([&]{return r.s->entered==Step::Fetch;});
        REQUIRE(r.s->now==start+4999&&r.c.phase()==Phase::Checking);
        r.s->now=start+5000;
        REQUIRE(r.c.poll(r.s->now)&&r.c.phase()==Phase::Downloading&&r.c.percent()==37);
        REQUIRE(r.c.nextWake(r.s->now)==start+5100);
        // Advance simulated time by three minutes. Each three-second segment
        // has thirty UI polls and a real worker-side progress publication.
        bool valid=true;
        for(int progress=38;progress<=97;++progress){
            for(int i=0;i<30;++i){
                r.s->now+=100;
                const auto now=r.s->now.load();
                r.c.poll(now);
                valid&=r.c.phase()==Phase::Downloading&&!r.c.committed()&&
                       r.c.nextWake(now)==now+100&&r.c.percent()==progress-1;
            }
            r.s->requestedProgress=progress;
            await([&]{return r.s->publishedProgress==progress;});
            REQUIRE(r.c.poll(r.s->now)&&r.c.percent()==progress&&r.c.phase()==Phase::Downloading);
        }
        REQUIRE(valid&&r.s->now==start+185000&&r.s->count(Step::Fetch)==1);
        REQUIRE(!r.s->count(Step::Verify)&&!r.s->count(Step::Handoff));
        r.s->resume=true;r.complete(Phase::Installing);
        REQUIRE(r.c.committed()&&r.c.percent()==100&&!r.s->acknowledged);
        REQUIRE(r.s->count(Step::Verify)==1&&r.s->count(Step::Handoff)==1);
    }
    {
        Rig r;r.s->hold=Step::Fetch;r.s->fault=Step::Fetch;r.click();r.entered(Step::Fetch);
        r.s->now=start+90000;
        REQUIRE(!r.c.poll(r.s->now)&&r.c.phase()==Phase::Downloading);
        r.s->resume=true;r.complete(Phase::Failed);
        REQUIRE(r.c.message()==L"模拟失败"&&!r.s->acknowledged);
        REQUIRE(!r.c.committed()&&!r.s->count(Step::Verify)&&!r.s->count(Step::Handoff));
    }
    {
        Rig r;r.s->hold=Step::Query;r.click();r.entered(Step::Query);
        r.s->now=start+5000;REQUIRE(r.c.poll(r.s->now));
        for(int i=0;i<25;++i){r.click();r.c.cancel();}
        r.click();r.s->now=start+10000;
        REQUIRE(r.c.poll(r.s->now)&&r.c.phase()==Phase::Failed);
        r.s->resume=true;r.drained();
        REQUIRE(r.s->count(Step::Query)==1&&!r.s->count(Step::Fetch));
        r.click();r.complete(Phase::Installing);
        REQUIRE(r.s->count(Step::Query)==2&&r.s->count(Step::Handoff)==1);
    }
    for(auto step:{Step::Verify,Step::Handoff}){
        Rig r;r.s->queryCost=2500;r.s->fetchCost=2499;r.s->hold=step;
        r.click();r.entered(step);r.s->now=start+180000;
        REQUIRE(!r.c.poll(r.s->now)&&!r.c.nextWake(r.s->now));
        REQUIRE(r.c.phase()==(step==Step::Verify?Phase::Verifying:Phase::Installing));
        r.s->resume=true;r.complete(Phase::Installing);
        REQUIRE(r.c.committed()&&r.s->count(Step::Handoff)==1);
    }
    std::puts("PASS check-only 5000 ms deadline, 30 s transfer, 1800 progress polls over 3 min, download I/O failure, queue and local steps");
}

void cancellationAndFailure(){
    for(auto step:{Step::Query,Step::Fetch,Step::Verify}){
        Rig r;r.s->hold=step;r.click();r.entered(step);
        if(step==Step::Fetch){
            r.s->now=start+120000;
            REQUIRE(!r.c.poll(r.s->now)&&r.c.phase()==Phase::Downloading);
        }
        r.c.cancel();
        REQUIRE(r.c.phase()==Phase::Idle&&!r.c.committed()&&!r.c.nextWake(start));
        r.s->resume=true;r.drained();
        if(step==Step::Fetch)REQUIRE(r.s->acknowledged&&!r.s->count(Step::Verify));
        REQUIRE(!r.s->count(Step::Handoff)&&r.s->plans==r.s->released&&!r.s->onUi);
        REQUIRE(!r.c.poll(start+50000)); // an abandoned result cannot re-enter the UI
    }
    for(auto step:{Step::Query,Step::Fetch,Step::Verify,Step::Empty,Step::Handoff}){
        Rig r;r.s->fault=step;r.click();r.complete(Phase::Failed);
        REQUIRE(!r.c.message().empty()&&!r.c.committed()&&!r.c.nextWake(start));
        REQUIRE(!r.c.poll(start+86400000)&&r.s->count(Step::Query)==1);
        r.s->fault=Step::None;r.click();r.complete(Phase::Installing);
        REQUIRE(r.s->count(Step::Handoff)==(step==Step::Handoff?2:1));
    }
    std::puts("PASS cancellation before install, cleanup, errors, no automatic retry and manual retry");
}
void session(){
    for(auto step:{Step::Query,Step::Fetch,Step::Verify,Step::Handoff}){
        auto s=std::make_shared<State>();s->hold=step;
        auto c=std::make_unique<Coordinator<Fake>>(std::make_shared<tb::background::Signal>(),Fake{s});
        c->check(start);await([&]{return s->entered==step;});
        auto before=GetTickCount64();c->sessionQuery();c->sessionEnd(true);
        REQUIRE(!c->committed()&&!c->nextWake(start)&&!c->poll(start));
        c.reset();
        REQUIRE(GetTickCount64()-before<200);
        s->resume=true;
        await([&]{return s.use_count()==1;});
        REQUIRE(s->count(Step::Handoff)==unsigned(step==Step::Handoff));
        REQUIRE(s->plans==s->released);
    }
    Rig r;r.s->hold=Step::Fetch;r.click();r.entered(Step::Fetch);
    r.c.sessionQuery();REQUIRE(!r.c.nextWake(start)&&!r.c.poll(start));
    r.c.sessionEnd(false);REQUIRE(r.c.poll(start)&&r.c.phase()==Phase::Idle);
    r.s->resume=true;r.drained();
    r.click();r.complete(Phase::Installing);
    std::puts("PASS nonblocking session end at every stage and aborted shutdown");
}
}
int main(int argc,char** argv){
    // Network-only validation belongs to update_github --live. This test
    // never submits a production service, even if invoked with --live.
    if(argc>2||(argc==2&&std::string_view(argv[1])!="--live"))return 2;
    try{
        manual();deadlines();cancellationAndFailure();session();
        std::printf("PASS %u manual update coordinator assertions, all services simulated.\n",checks);
        return 0;
    }catch(const Failure&){std::fputs("Offline coordinator test failed or timed out.\n",stderr);return 1;}
}
