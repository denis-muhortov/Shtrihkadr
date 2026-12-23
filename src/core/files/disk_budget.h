#pragma once
#include <cstdint>

#include "../geometry/geometry.h"

namespace sk {

enum class Quality : std::uint8_t { Economy, Standard, High };

struct EncodeProfile {
    SizeI frame;
    int fps = 30;
    int videoBitrate = 8'000'000;
    int audioBitrate = 160'000;
};

// Битрейт по размеру кадра, частоте и качеству. 1080p, 30 к/с, Standard → 8 Мбит/с.
int videoBitrate(SizeI frame, int fps, Quality quality);

struct DiskBudget {
    std::uint64_t bytesPerSecond = 0;
    std::uint64_t reserve = 0;        // неснижаемый остаток сверх сборки
};
DiskBudget diskBudget(const EncodeProfile& profile);

enum class DiskState : std::uint8_t { Ok, Low, Critical };
struct DiskForecast {
    DiskState state = DiskState::Ok;
    std::int64_t secondsLeft = 0;  // сколько ещё можно писать с учётом места на сборку MP4
};
// written — уже записано фрагментами. При сборке нужны и фрагменты, и готовый файл,
// поэтому каждый новый байт ролика резервирует два. Low — меньше 3 минут, Critical — пора завершать.
DiskForecast forecastDisk(std::uint64_t freeBytes, std::uint64_t written, const DiskBudget& budget);

}  // namespace sk
