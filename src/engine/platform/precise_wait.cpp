#include "precise_wait.h"

#include <algorithm>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace sk {

UniqueEvent makePreciseTimer() {
    HANDLE timer = ::CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                            TIMER_ALL_ACCESS);
    if (!timer) timer = ::CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
    return UniqueEvent(timer);
}

bool armTimer(const UniqueEvent& timer, Ticks duration) {
    LARGE_INTEGER due{};
    due.QuadPart = -std::max<Ticks>(duration, 1);
    return timer && ::SetWaitableTimer(timer.get(), &due, 0, nullptr, nullptr, FALSE);
}

void preciseSleep(Ticks duration) {
    // Свой таймер у каждого потока: ожидания потоков видео и кодирования не должны мешать друг другу.
    thread_local const UniqueEvent timer = makePreciseTimer();
    if (!armTimer(timer, duration) || ::WaitForSingleObject(timer.get(), 100) != WAIT_OBJECT_0) ::Sleep(1);
}

}  // namespace sk
