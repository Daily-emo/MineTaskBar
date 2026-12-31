#pragma once
#include <windows.h>
#include <future>
#include <memory>
#include <thread>
#include <type_traits>
#include <utility>

namespace tb::background {
class Signal {
    HANDLE handle_{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
public:
    Signal()=default;
    Signal(Signal const&)=delete;Signal& operator=(Signal const&)=delete;
    ~Signal(){if(handle_)CloseHandle(handle_);}
    HANDLE Handle() const noexcept{return handle_;}
    void Notify() const noexcept {if(handle_)SetEvent(handle_);}
};
template<class Fn> auto DispatchBackground(std::shared_ptr<Signal> wake,Fn&& fn){
    using Task=std::packaged_task<std::invoke_result_t<Fn>()>;
    struct Job {
        Task task;
        std::shared_ptr<Signal> wake;
        void Finish() {task();if(wake)wake->Notify();}
        static void CALLBACK Invoke(PTP_CALLBACK_INSTANCE,void* context) noexcept {
            std::unique_ptr<Job> job(static_cast<Job*>(context));
            // packaged_task stores any exception in the shared state. Work must be
            // complete before the event allows UI code to observe that state.
            job->Finish();
        }
    };
    auto job=std::make_unique<Job>(Job{Task(std::forward<Fn>(fn)),std::move(wake)});
    auto work=job->task.get_future();
    auto* owner=job.release();
    if(!TrySubmitThreadpoolCallback(&Job::Invoke,owner,nullptr)){
        // Keep the original scheduling path only if the Windows pool rejects it.
        std::thread([held=std::unique_ptr<Job>(owner)]() mutable {held->Finish();}).detach();
    }
    return work;
}
}
