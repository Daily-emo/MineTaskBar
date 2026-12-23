#pragma once
#include <windows.h>
#include <future>
#include <memory>
#include <thread>
#include <type_traits>
#include <utility>

namespace taskbar {
class UiWake {
    HANDLE handle_{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
public:
    UiWake()=default;
    UiWake(UiWake const&)=delete;UiWake& operator=(UiWake const&)=delete;
    ~UiWake(){if(handle_)CloseHandle(handle_);}
    HANDLE Handle() const noexcept{return handle_;}
    void Signal() const noexcept {if(handle_)SetEvent(handle_);}
};
template<class Fn> auto DispatchBackground(std::shared_ptr<UiWake> wake,Fn&& fn){
    using Task=std::packaged_task<std::invoke_result_t<Fn>()>;
    struct Job {
        Task task;
        std::shared_ptr<UiWake> wake;
        void Finish() {task();if(wake)wake->Signal();}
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
