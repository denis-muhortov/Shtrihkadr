#include "disk_budget.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace sk {
namespace {

constexpr double kReferencePixels = 1920.0 * 1080.0;
constexpr double kReferenceBitrate = 8'000'000;
constexpr double kMinBitrate = 1'000'000;
constexpr double kMaxBitrate = 60'000'000;
constexpr std::uint64_t kMinReserve = 256ull * 1024 * 1024;
constexpr std::uint64_t kReserveSeconds = 30;
constexpr std::int64_t kLowSeconds = 180;
// Три фрагмента по 5 секунд: успеть закрыть текущий и начать сборку.
constexpr std::int64_t kCriticalSeconds = 15;

double qualityFactor(Quality quality) {
    switch (quality) {
        case Quality::Economy: return 0.6;
        case Quality::High: return 1.5;
        case Quality::Standard: break;
    }
    return 1.0;
}

}  // namespace

int videoBitrate(SizeI frame, int fps, Quality quality) {
    const double pixels = std::max(0, frame.w) * static_cast<double>(std::max(0, frame.h));
    // Соседние кадры при 60 к/с похожи, поэтому поток растёт в полтора раза, а не вдвое.
    const double fpsFactor = 0.5 + std::max(0, fps) / 60.0;
    const double factor = qualityFactor(quality);
    const double raw = kReferenceBitrate * (pixels / kReferencePixels) * fpsFactor * factor;
    const double bounded = std::clamp(raw, kMinBitrate * factor, kMaxBitrate);
    return static_cast<int>(std::lround(bounded / 10'000.0)) * 10'000;
}

DiskBudget diskBudget(const EncodeProfile& profile) {
    DiskBudget budget;
    budget.bytesPerSecond = (static_cast<std::uint64_t>(std::max(0, profile.videoBitrate)) +
                             static_cast<std::uint64_t>(std::max(0, profile.audioBitrate))) / 8;
    budget.reserve = std::max(kMinReserve, budget.bytesPerSecond * kReserveSeconds);
    return budget;
}

DiskForecast forecastDisk(std::uint64_t freeBytes, std::uint64_t written, const DiskBudget& budget) {
    DiskForecast forecast;
    // Вычитание по шагам: сумма reserve + written могла бы переполниться.
    std::uint64_t available = freeBytes > budget.reserve ? freeBytes - budget.reserve : 0;
    available = available > written ? available - written : 0;
    constexpr auto kForever = std::numeric_limits<std::int64_t>::max();
    if (budget.bytesPerSecond == 0) {
        forecast.secondsLeft = available > 0 ? kForever : 0;
    } else {
        const std::uint64_t seconds = available / 2 / budget.bytesPerSecond;
        forecast.secondsLeft = static_cast<std::int64_t>(std::min(seconds, static_cast<std::uint64_t>(kForever)));
    }
    if (forecast.secondsLeft <= kCriticalSeconds) {
        forecast.state = DiskState::Critical;
    } else if (forecast.secondsLeft < kLowSeconds) {
        forecast.state = DiskState::Low;
    }
    return forecast;
}

}  // namespace sk
