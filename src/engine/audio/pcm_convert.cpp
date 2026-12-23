#include "pcm_convert.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../../core/base/time.h"

namespace sk {
namespace {

constexpr float kSide = 0.70710678f;

struct Weight {
    DWORD speaker;
    float left;
    float right;
};

// Биты маски идут в порядке каналов. LFE в стерео не подмешиваем.
constexpr Weight kWeights[] = {
    {0x1, 1.0f, 0.0f},    {0x2, 0.0f, 1.0f},    {0x4, kSide, kSide}, {0x8, 0.0f, 0.0f},
    {0x10, kSide, 0.0f},  {0x20, 0.0f, kSide},  {0x40, 1.0f, 0.0f},  {0x80, 0.0f, 1.0f},
    {0x100, 0.5f, 0.5f},  {0x200, kSide, 0.0f}, {0x400, 0.0f, kSide},
};

}  // namespace

std::optional<StereoConverter> StereoConverter::create(const WAVEFORMATEX& format) {
    WORD tag = format.wFormatTag;
    DWORD mask = 0;
    if (tag == WAVE_FORMAT_EXTENSIBLE) {
        if (format.cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) return std::nullopt;
        const auto& extended = reinterpret_cast<const WAVEFORMATEXTENSIBLE&>(format);
        // Data1 подформатов KSDATAFORMAT_SUBTYPE_* совпадает с обычным тегом формата.
        tag = static_cast<WORD>(extended.SubFormat.Data1);
        mask = extended.dwChannelMask;
    }
    StereoConverter converter;
    converter.channels_ = format.nChannels;
    converter.rate_ = static_cast<int>(format.nSamplesPerSec);
    converter.blockAlign_ = format.nBlockAlign;
    const int bits = format.wBitsPerSample;
    if (tag == WAVE_FORMAT_IEEE_FLOAT && bits == 32) converter.kind_ = Kind::Float32;
    else if (tag == WAVE_FORMAT_PCM && bits == 16) converter.kind_ = Kind::Int16;
    else if (tag == WAVE_FORMAT_PCM && bits == 24) converter.kind_ = Kind::Int24;
    else if (tag == WAVE_FORMAT_PCM && bits == 32) converter.kind_ = Kind::Int32;
    else return std::nullopt;

    const int channels = converter.channels_;
    if (channels < 1 || channels > kMaxChannels || converter.rate_ < 8'000 || converter.rate_ > 768'000 ||
        converter.blockAlign_ != channels * (bits / 8)) {
        return std::nullopt;
    }
    if (channels == 1) {
        converter.left_[0] = converter.right_[0] = 1.0f;
        return converter;
    }
    int channel = 0;
    for (const Weight& weight : kWeights) {
        if (channel >= channels) break;
        if ((mask & weight.speaker) == 0) continue;
        converter.left_[static_cast<std::size_t>(channel)] = weight.left;
        converter.right_[static_cast<std::size_t>(channel)] = weight.right;
        ++channel;
    }
    if (channel == 0) {  // маски нет: первые два канала — передние
        converter.left_[0] = 1.0f;
        converter.right_[1] = 1.0f;
    }
    return converter;
}

float StereoConverter::sample(const BYTE* data) const {
    switch (kind_) {
        case Kind::Float32: {
            float value = 0;
            std::memcpy(&value, data, sizeof(value));
            return std::isfinite(value) ? value : 0.0f;
        }
        case Kind::Int16: {
            std::int16_t value = 0;
            std::memcpy(&value, data, sizeof(value));
            return static_cast<float>(value) / 32'768.0f;
        }
        case Kind::Int24: {
            const std::uint32_t raw = (static_cast<std::uint32_t>(data[0]) << 8) |
                                      (static_cast<std::uint32_t>(data[1]) << 16) |
                                      (static_cast<std::uint32_t>(data[2]) << 24);
            return static_cast<float>(static_cast<std::int32_t>(raw)) / 2'147'483'648.0f;
        }
        case Kind::Int32: {
            std::int32_t value = 0;
            std::memcpy(&value, data, sizeof(value));
            return static_cast<float>(value) / 2'147'483'648.0f;
        }
    }
    return 0.0f;
}

void StereoConverter::reset() {
    previous_ = {};
    position_ = 0;
}

double StereoConverter::convert(const BYTE* data, std::size_t frames, std::vector<float>& out) {
    out.clear();
    if (frames == 0) return 0;
    mixed_.assign(frames * 2, 0.0f);
    if (data != nullptr) {
        const int bytes = blockAlign_ / channels_;
        for (std::size_t frame = 0; frame < frames; ++frame) {
            const BYTE* source = data + frame * static_cast<std::size_t>(blockAlign_);
            for (int channel = 0; channel < channels_; ++channel) {
                const float value = sample(source + channel * bytes);
                mixed_[frame * 2] += value * left_[static_cast<std::size_t>(channel)];
                mixed_[frame * 2 + 1] += value * right_[static_cast<std::size_t>(channel)];
            }
        }
    }
    if (rate_ == kAudioRate) {
        out.swap(mixed_);
        return 0;
    }
    // Линейная интерполяция; кадр с номером -1 — последний из предыдущего блока.
    const double step = static_cast<double>(rate_) / kAudioRate;
    const auto last = static_cast<std::ptrdiff_t>(frames) - 1;
    const double first = position_;
    while (position_ <= static_cast<double>(last)) {
        const auto index = static_cast<std::ptrdiff_t>(std::floor(position_));
        const auto fraction = static_cast<float>(position_ - static_cast<double>(index));
        const std::ptrdiff_t next = std::min(index + 1, last);
        for (int side = 0; side < 2; ++side) {
            const float a = index < 0 ? previous_[static_cast<std::size_t>(side)]
                                      : mixed_[static_cast<std::size_t>(index * 2 + side)];
            const float b = mixed_[static_cast<std::size_t>(next * 2 + side)];
            out.push_back(a + (b - a) * fraction);
        }
        position_ += step;
    }
    position_ -= static_cast<double>(frames);
    previous_ = {mixed_[static_cast<std::size_t>(last * 2)], mixed_[static_cast<std::size_t>(last * 2 + 1)]};
    return first / rate_;
}

}  // namespace sk
