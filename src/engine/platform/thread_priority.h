#pragma once
#include "win.h"

namespace sk {

// Потоки записи опережают обычную работу других программ: иначе на занятом процессоре каждое пробуждение ждёт
// целый квант и в ролике появляются дыры. Сами они большую часть времени спят и компьютер не занимают.
class ThreadPriority {
public:
    ThreadPriority() : previous_(::GetThreadPriority(::GetCurrentThread())) {
        ::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    }
    ~ThreadPriority() {
        if (previous_ != THREAD_PRIORITY_ERROR_RETURN) ::SetThreadPriority(::GetCurrentThread(), previous_);
    }
    ThreadPriority(const ThreadPriority&) = delete;
    ThreadPriority& operator=(const ThreadPriority&) = delete;

private:
    int previous_;
};

}  // namespace sk
