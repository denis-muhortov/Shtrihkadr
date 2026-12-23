#pragma once
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace sk {

// Один рабочий поток с очередью. Деструктор дожидается текущей задачи, остальные отбрасывает.
class WorkQueue {
public:
    enum class Apartment : unsigned char { Single, Multi };  // Single нужен оболочке Windows

    explicit WorkQueue(Apartment apartment);
    ~WorkQueue();
    WorkQueue(const WorkQueue&) = delete;
    WorkQueue& operator=(const WorkQueue&) = delete;

    void post(std::function<void()> task);

private:
    void run(Apartment apartment);

    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> tasks_;
    bool stopping_ = false;
    std::thread thread_;
};

}  // namespace sk
