#pragma once
#include "model.hpp"
#include "../core/background.hpp"
#include <utility>
#ifndef MINE_HISTORY_PREVIEW
#include "github.hpp"
#include "handoff.hpp"
#include "serial_work.hpp"
#endif

namespace tb::update {
using Signal=std::shared_ptr<background::Signal>;

#ifdef MINE_HISTORY_PREVIEW
// The preview never includes network, staging or installation code.
class Controller {
    Phase phase_{};
    std::wstring message_;
    int percent_{};
public:
    explicit Controller(const Signal&){}
    Phase phase() const{return phase_;}
    int percent() const{return percent_;}
    const std::wstring& message() const{return message_;}
    std::optional<Tick> nextWake(Tick) const{return {};}
    void preview(Phase phase,std::wstring message={},int percent=0){
        phase_=phase;message_=std::move(message);percent_=percent;
    }
};
#else
struct ReleaseService {
    using Plan=Pending;
    Offer query(Job& job) const{return {latestVersion(job),0,{}};}
    auto fetch(Offer& offer,Job& job) const{
        offer=releaseManifest(offer.version,job);
        return download(offer,job);
    }
    auto verify(const Offer& offer,const std::vector<std::uint8_t>& bytes) const{return prepare(offer,bytes);}
    void handoff(Plan& plan) const{begin(plan);}
};

template<class Service>
class Coordinator {
    // The worker owns its payload and its temporary files until handoff. A
    // cancelled or expired click cannot publish to a newer attempt's state.
    struct Attempt {
        Job job;
        Signal wake;
        Version version{}; // Immutable once Checking ends. The manifest stays on the worker.
        std::atomic<Phase> stage{Phase::Checking};
        explicit Attempt(Tick now,Signal signal):job(now),wake(std::move(signal)){}
        bool advance(Phase from,Phase to){
            if(!stage.compare_exchange_strong(from,to))return false;
            if(wake)wake->Notify();
            return true;
        }
        void checkTime(Service& service)const{
            if constexpr(requires{service.now();})github::remainingCheck(job,service.now());
            else github::remainingCheck(job);
        }
        void run(Service& service){
            checkTime(service); // Queue time counts toward the check only.
            auto offer=service.query(job);
            checkTime(service);
            version=offer.version;
            if(version<=current){
                advance(Phase::Checking,Phase::Current);
                return;
            }
            if(!advance(Phase::Checking,Phase::Downloading))return;
            github::requireActive(job);
            auto bytes=service.fetch(offer,job);
            if(!advance(Phase::Downloading,Phase::Verifying))return;
            auto plan=service.verify(offer,bytes);
            if(!plan)throw Error{L"未能准备更新文件。"};
            // Cancellation and installation race on the same transition. Once
            // handoff wins, only a clean shutdown and exit code 72 can commit it.
            if(!advance(Phase::Verifying,Phase::Installing))return;
            service.handoff(*plan);
        }
    };
    Signal wake_;
    Service service_;
    SerialWork queue_;
    std::shared_ptr<Attempt> active_;
    std::future<void> task_,retiring_;
    Phase phase_{Phase::Idle};
    int percent_{};
    std::wstring message_;
    bool committed_{},querying_{},ended_{},resumeRefresh_{};

    bool ready() const{
        return task_.valid()&&task_.wait_for(std::chrono::milliseconds(0))==std::future_status::ready;
    }
    void failed(std::wstring why){
        if(active_)active_->job.cancelled=true;
        task_={};active_.reset();phase_=Phase::Failed;percent_=0;
        message_=std::move(why);
    }
    bool show(Phase stage){
        const int pct=stage==Phase::Downloading?active_->job.percent.load():
            (stage==Phase::Verifying||stage==Phase::Installing)?100:0;
        if(stage==phase_&&pct==percent_)return false;
        if(stage!=phase_){
            if(stage==Phase::Current)message_=L"GitHub 最新版本 "+versionText(active_->version);
            else if(stage==Phase::Downloading||stage==Phase::Verifying)
                message_=L"版本 "+versionText(active_->version);
            else if(stage==Phase::Installing)message_=L"校验通过，正在准备重启";
        }
        phase_=stage;percent_=pct;
        return true;
    }
public:
    explicit Coordinator(Signal wake,Service service={}):wake_(std::move(wake)),service_(std::move(service)){}
    ~Coordinator(){
        cancel();
        if(ended_)return;
        // Only local file work is drained on ordinary exit. Never join HTTP.
        if(retiring_.valid())retiring_.wait();
        if(active_&&active_->stage==Phase::Installing&&task_.valid())task_.wait();
    }
    Phase phase() const{return phase_;}
    int percent() const{return percent_;}
    const std::wstring& message() const{return message_;}
    bool committed() const{return committed_;}
    void check(Tick now){
        if(active_||querying_||ended_||committed_)return;
        try{
            active_=std::make_shared<Attempt>(now,wake_);
            phase_=Phase::Checking;percent_=0;message_=L"正在连接 GitHub";
            task_=queue_.submit(wake_,[attempt=active_,service=service_]()mutable{attempt->run(service);});
        }catch(...){failed(L"更新任务无法启动，请重试。");}
    }
    void cancel() noexcept{
        if(!active_)return;
        auto stage=active_->stage.load();
        while(stage!=Phase::Installing){
            if(!active_->stage.compare_exchange_strong(stage,Phase::Idle))continue;
            active_->job.cancelled=true;
            // Serial execution means any older discarded verification is done
            // by the time another operation reaches the local verifier.
            if(stage==Phase::Verifying)retiring_=std::move(task_);
            else task_={};
            active_.reset();phase_=Phase::Idle;percent_=0;message_.clear();
            break;
        }
    }
    void sessionQuery() noexcept{
        querying_=true;
        const auto before=phase_;
        cancel();
        resumeRefresh_|=phase_!=before;
    }
    void sessionEnd(bool confirmed) noexcept{
        querying_=confirmed;
        if(confirmed){ended_=true;cancel();committed_=false;}
    }
    std::optional<Tick> nextWake(Tick now) const{
        if(querying_||ended_)return {};
        if(resumeRefresh_)return now;
        if(!active_)return {};
        const auto stage=active_->stage.load();
        if(ready()||stage!=phase_)return now;
        if(stage==Phase::Checking){
            const auto end=active_->job.checkDeadline;
            if(now>=end)return now;
            if((!wake_||!wake_->Handle())&&end-now>100)return now+100;
            return end;
        }
        if(stage==Phase::Downloading){
            if(active_->job.percent.load()!=percent_)return now;
            return now+100;
        }
        if(!wake_||!wake_->Handle())return now+100;
        return {};
    }
    bool poll(Tick now){
        if(querying_||ended_)return false;
        if(std::exchange(resumeRefresh_,false))return true;
        if(!active_)return false;
        auto stage=active_->stage.load();
        if(stage==Phase::Checking&&now>=active_->job.checkDeadline){
            if(active_->stage.compare_exchange_strong(stage,Phase::Failed)){
                failed(github::checkTimeout);
                return true;
            }
        }
        if(!ready())return show(stage);
        try{
            task_.get();
            stage=active_->stage.load();
            show(stage);
            committed_=stage==Phase::Installing;
            active_.reset();
        }catch(const Error& e){failed(e.message);}
         catch(...){failed(L"更新未完成，请重试。");}
        return true;
    }
};
using Controller=Coordinator<ReleaseService>;
#endif
}
