#pragma once
// Внутреннее: собственное преобразование mix format устройства в float 48 кГц стерео. Нужно,
// когда устройство отвергает AUTOCONVERTPCM.
#include "../platform/win.h"  // раньше mmreg.h: нужны типы windows.h и NOMINMAX

#include <mmreg.h>

#include <array>
#include <optional>
#include <vector>

namespace sk {

class StereoConverter {
public:
    // nullopt для форматов кроме float32 и PCM 16/24/32.
    static std::optional<StereoConverter> create(const WAVEFORMATEX& format);

    // data == nullptr — тишина из frames кадров. out заменяется стерео 48 кГц. Возвращает время
    // первого выходного кадра относительно первого входного, в секундах (может быть чуть меньше 0).
    double convert(const BYTE* data, std::size_t frames, std::vector<float>& out);
    void reset();  // после разрыва потока

    int sourceRate() const { return rate_; }

private:
    enum class Kind : std::uint8_t { Float32, Int16, Int24, Int32 };
    static constexpr int kMaxChannels = 18;

    float sample(const BYTE* data) const;

    Kind kind_ = Kind::Float32;
    int channels_ = 2;
    int rate_ = 48'000;
    int blockAlign_ = 8;
    std::array<float, kMaxChannels> left_{};
    std::array<float, kMaxChannels> right_{};
    std::vector<float> mixed_;  // стерео на исходной частоте
    std::array<float, 2> previous_{};
    double position_ = 0;  // позиция следующего выходного кадра в кадрах следующего блока
};

}  // namespace sk
