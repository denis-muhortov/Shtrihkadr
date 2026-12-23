#include "clock.h"

#include "win.h"

namespace sk {
namespace {

std::int64_t counterFrequency() {
    static const std::int64_t value = [] {
        LARGE_INTEGER frequency{};
        ::QueryPerformanceFrequency(&frequency);  // начиная с XP не отказывает
        return frequency.QuadPart > 0 ? frequency.QuadPart : kTicksPerSecond;
    }();
    return value;
}

}  // namespace

Ticks now() {
    LARGE_INTEGER counter{};
    ::QueryPerformanceCounter(&counter);
    const std::int64_t frequency = counterFrequency();
    // Целая и дробная части раздельно: прямое умножение переполняется после долгой работы системы.
    return counter.QuadPart / frequency * kTicksPerSecond +
           counter.QuadPart % frequency * kTicksPerSecond / frequency;
}

LocalDateTime localDateTime() {
    SYSTEMTIME time{};
    ::GetLocalTime(&time);
    return LocalDateTime{time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond};
}

std::int64_t unixTime() {
    FILETIME file{};
    ::GetSystemTimeAsFileTime(&file);
    const auto value = (static_cast<std::uint64_t>(file.dwHighDateTime) << 32) | file.dwLowDateTime;
    constexpr std::int64_t kEpochShift = 116'444'736'000'000'000;  // 1601 → 1970 в интервалах по 100 нс
    return (static_cast<std::int64_t>(value) - kEpochShift) / kTicksPerSecond;
}

}  // namespace sk
