#pragma once
#include "../core/background.hpp"
#include <mutex>
#include <utility>

namespace tb::update {
// At most one active request and one pending retry. The controller invalidates
// the previous click before submitting its replacement. No resident thread.
class SerialWork {
    using Task=std::packaged_task<void()>;
    struct Queue {
        std::mutex mutex;
        Task pending;
        bool running{};
        void drain(){
            SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
            for(;;){
                Task task;
                {
                    std::lock_guard lock(mutex);
                    if(!pending.valid()){running=false;return;}
                    task=std::move(pending);
                }
                task();
            }
        }
    };
    std::shared_ptr<Queue> queue_;
public:
    template<class Fn> std::future<void> submit(std::shared_ptr<background::Signal> wake,Fn fn){
        if(!queue_)queue_=std::make_shared<Queue>();
        Task run(std::move(fn));
        auto result=run.get_future();
        Task work([run=std::move(run),wake=std::move(wake)]()mutable{
            run(); // Make the result visible before signalling the UI.
            if(wake)wake->Notify();
        });
        std::lock_guard lock(queue_->mutex);
        queue_->pending=std::move(work);
        if(!queue_->running){
            queue_->running=true;
            try{std::thread([q=queue_]{q->drain();}).detach();}
            catch(...){queue_->running=false;queue_->pending={};throw;}
        }
        return result;
    }
};
}
