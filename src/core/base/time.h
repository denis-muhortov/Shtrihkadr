#pragma once
#include <cstdint>

namespace sk {

// Единая монотонная шкала приложения: 100-наносекундные интервалы QPC.
// В этих же единицах приходят метки WGC (SystemRelativeTime) и WASAPI (QPC position).
using Ticks = std::int64_t;

inline constexpr Ticks kTicksPerSecond = 10'000'000;
inline constexpr Ticks kTicksPerMs = 10'000;
inline constexpr int kAudioRate = 48'000;
inline constexpr int kAudioChannels = 2;

// Переводы без накопления ошибки: целая и дробная части считаются отдельно.
constexpr std::int64_t ticksToSamples(Ticks t) {
    const std::int64_t s = t / kTicksPerSecond;
    const std::int64_t r = t % kTicksPerSecond;
    return s * kAudioRate + r * kAudioRate / kTicksPerSecond;
}
constexpr Ticks samplesToTicks(std::int64_t samples) {
    const std::int64_t s = samples / kAudioRate;
    const std::int64_t r = samples % kAudioRate;
    return s * kTicksPerSecond + r * kTicksPerSecond / kAudioRate;
}
constexpr Ticks frameToTicks(std::int64_t frame, int fps) {
    return frame / fps * kTicksPerSecond + frame % fps * kTicksPerSecond / fps;
}

}  // namespace sk
