#include "work_queue.h"

#include <objbase.h>

#include "../../engine/platform/journal.h"

namespace sk {

WorkQueue::WorkQueue(Apartment apartment) : thread_([this, apartment] { run(apartment); }) {}

WorkQueue::~WorkQueue() {
    {
        const std::lock_guard lock(mutex_);
        stopping_ = true;
        tasks_.clear();
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void WorkQueue::post(std::function<void()> task) {
    {
        const std::lock_guard lock(mutex_);
        if (stopping_) return;
        tasks_.push_back(std::move(task));
    }
    wake_.notify_one();
}

void WorkQueue::run(Apartment apartment) {
    const HRESULT com = CoInitializeEx(
        nullptr, apartment == Apartment::Single ? COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE
                                                : COINIT_MULTITHREADED);
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return stopping_ || !tasks_.empty(); });
            if (stopping_) break;
            task = std::move(tasks_.front());
            tasks_.pop_front();
        }
        try {
            task();
        } catch (...) {
            // Задача обязана вернуть свою ошибку сама; поток при этом должен остаться живым.
            journal("work.exception");
        }
    }
    if (SUCCEEDED(com)) CoUninitialize();
}

}  // namespace sk
