#pragma once
#include "../storage/ledger.hpp"
#include <atomic>
#include <condition_variable>
#include <memory>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

namespace tb::sampling {
// One owner for Ledger, including its dirty bytes and redo transaction. The
// sampler only accumulates a per-day tail. The display can combine the last
// immutable snapshot, one in-flight batch and that tail without waiting for I/O.
template<class Store=Ledger>
class HistoryWriter {
    enum class Request { Idle, Review, Checkpoint, Finish };
    static constexpr u64 intervalMs=30000, threshold=1000000;
    Store store_;
    std::function<void()> loaded_;
    std::thread thread_;
    std::mutex lifecycle_;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    Request request_{};
    std::shared_ptr<const Rows> base_,writing_;
    Rows queued_;
    u64 queuedBytes_{},unflushed_{},lastReview_{};
    std::atomic_bool ready_{},lost_{};
    bool stopping_{},retry_{},saved_{true};

    // Called with mutex_ held. A pending request subsumes all weaker requests.
    void ask(Request next) noexcept {
        if(next<=request_)return;
        bool wake=request_==Request::Idle;
        request_=next;
        if(wake)changed_.notify_one();
    }
    void publish(){
        auto fresh=std::make_shared<const Rows>(store_.rows);
        const bool first=!ready_;
        {
            std::lock_guard lock(mutex_);
            base_.swap(fresh);
            writing_.reset();
            ready_=true;
        } // Destroy the old large snapshot outside the producer lock.
        if(first && loaded_)loaded_();
    }
    void run(){
        if(!ready_ && store_.load())publish();
        for(;;){
            Request work;
            {
                std::unique_lock lock(mutex_);
                changed_.wait(lock,[&]{return request_!=Request::Idle;});
                work=std::exchange(request_,Request::Idle);
            }
            const bool final=work==Request::Finish;
            if(!ready_){
                // A locked or unrecognized primary must never be replaced with a
                // partial ledger. Keep all observations while waiting to retry.
                if(!store_.load()){
                    if(final){saved_=false;return;}
                    continue;
                }
                publish();
            }
            auto batch=std::make_shared<Rows>();
            {
                std::lock_guard lock(mutex_);
                batch->swap(queued_);
                queuedBytes_=0;
                if(!batch->empty())writing_=batch;
            }
            for(const auto& [day,bytes]:*batch){
                // Ledger::add refuses overflow; don't claim a complete shutdown
                // if the on-disk totals could not accommodate an accepted delta.
                auto before=store_.rows.find(day);
                const auto old=before==store_.rows.end()?Bytes{}:before->second;
                store_.add(day,bytes);
                auto after=store_.rows.find(day);
                if(after==store_.rows.end()||
                   (after->second.up==old.up&&after->second.down==old.down))lost_=true;
            }
            // Failed commits remain owned by Ledger, including DurableRedo.
            // Re-enqueuing the batch here would account for the same bytes twice.
            const bool refresh=!batch->empty()||store_.dirty;
            const bool ok=store_.flush(work!=Request::Review);
            if(refresh)publish(); // A clean final drain need not clone a large historical table.
            {
                std::lock_guard lock(mutex_);
                retry_=!ok;
                unflushed_=store_.dirty; // A successful sub-threshold review can retain a dirty tail.
                if(final){saved_=ok&&!lost_;return;}
            }
        }
    }
public:
    explicit HistoryWriter(Store store,std::function<void()> loaded={})
        :store_(std::move(store)),loaded_(std::move(loaded)){}
    ~HistoryWriter(){stop();}
    HistoryWriter(const HistoryWriter&)=delete;
    HistoryWriter& operator=(const HistoryWriter&)=delete;

    void start(u64 now){
        std::lock_guard life(lifecycle_);
        if(thread_.joinable())return;
        {
            std::lock_guard lock(mutex_);
            stopping_=false;request_=Request::Idle;lastReview_=now;
        }
        thread_=std::thread([this]{
            try{run();}
            catch(...){saved_=false;}
        });
    }
    void observe(unsigned day,Bytes bytes,u64 now){
        std::lock_guard lock(mutex_);
        if(stopping_)return;
        if(bytes.up||bytes.down){
            if(ledger_detail::append(queued_,day,bytes)){
                const auto total=bytes.up+bytes.down;
                queuedBytes_=sumOk(queuedBytes_,total)?queuedBytes_+total:UINT64_MAX;
            }else lost_=true;
        }
        if(now<lastReview_){lastReview_=now;return;}
        if(now-lastReview_>=intervalMs){
            lastReview_=now;
            if(!ready_||retry_||queuedBytes_>=threshold||unflushed_>=threshold-queuedBytes_)
                ask(Request::Review);
        }
    }
    bool ready()const noexcept{return ready_.load();}
    // No writer reference escapes. Materialization can run on another
    // thread, even after later commits or destruction of the sampler.
    auto capture(bool* ready=nullptr)const{
        std::shared_ptr<const Rows> base,batch;
        Rows tail;
        {
            std::lock_guard lock(mutex_);
            base=base_;batch=writing_;tail=queued_;
            if(ready)*ready=bool(base);
        }
        return [base=std::move(base),batch=std::move(batch),tail=std::move(tail)]{
            Rows result=base?*base:Rows{};
            if(batch)for(const auto& [day,n]:*batch)ledger_detail::append(result,day,n);
            for(const auto& [day,n]:tail)ledger_detail::append(result,day,n);
            return result;
        };
    }
    Rows rows(bool* ready=nullptr)const{return capture(ready)();}
    void checkpoint()noexcept{
        std::lock_guard lock(mutex_);
        if(!stopping_)ask(Request::Checkpoint);
    }
    void requestStop()noexcept{
        std::lock_guard lock(mutex_);
        if(!std::exchange(stopping_,true))ask(Request::Finish);
    }
    bool stop(){
        std::lock_guard life(lifecycle_);
        requestStop();
        if(thread_.joinable())thread_.join();
        return saved_;
    }
};
}
