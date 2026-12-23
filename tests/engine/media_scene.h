#pragma once
// Искусственная сцена и тон для тестов кодирования и фрагментов. Номер кадра записан цветными
// квадратами в двоичном виде, поэтому после сжатия и сборки видно, какой кадр где оказался.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <system_error>
#include <utility>
#include <vector>

#include "../../src/engine/encode/encoders.h"
#include "../../src/engine/encode/segments.h"
#include "../check.h"

namespace sktest::media {

inline constexpr sk::SizeI kFrame{320, 180};  // высота не кратна 16: проверяется обрезка декодера
inline constexpr int kFps = 30;
inline constexpr int kBits = 10;
inline constexpr int kSquare = 32;
inline constexpr double kToneHz = 440.0;
inline constexpr double kToneAmplitude = 0.5;

inline bool available() {
    const sk::MediaFoundationScope scope;
    if (!scope.error()) return true;
    std::printf("  ПРОПУСК: нет Media Foundation\n");
    return false;
}

struct TempFolder {
    std::filesystem::path path;
    explicit TempFolder(const char* name) : path(std::filesystem::temp_directory_path() / "sk-tests" / name) {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        std::filesystem::create_directories(path, ec);
    }
    ~TempFolder() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
    TempFolder(const TempFolder&) = delete;
    TempFolder& operator=(const TempFolder&) = delete;
};

inline sk::Image scene(std::int64_t number) {
    sk::Image image(kFrame);
    for (int y = 0; y < kFrame.h; ++y) {
        std::uint8_t* row = image.row(y);
        for (int x = 0; x < kFrame.w; ++x) {
            const bool bar = y > kFrame.h / 2 && (x + static_cast<int>(number % 1000) * 4) % kFrame.w < 24;
            const auto gray = static_cast<std::uint8_t>(bar ? 220 : 40 + x % 64);
            std::uint8_t b = gray, g = gray, r = gray;
            if (y >= 8 && y < 8 + kSquare && x < kBits * kSquare) {
                const bool one = ((number >> (x / kSquare)) & 1) != 0;
                b = 40;
                g = one ? std::uint8_t{40} : std::uint8_t{200};
                r = one ? std::uint8_t{220} : std::uint8_t{40};
            }
            row[x * 4] = b;
            row[x * 4 + 1] = g;
            row[x * 4 + 2] = r;
            row[x * 4 + 3] = 255;
        }
    }
    return image;
}

inline std::int64_t sceneNumber(const sk::Image& image) {
    if (image.size != kFrame) return -1;
    std::int64_t number = 0;
    for (int bit = 0; bit < kBits; ++bit) {
        const std::uint8_t* p = image.row(8 + kSquare / 2) + (bit * kSquare + kSquare / 2) * 4;
        if (p[2] > p[1]) number |= std::int64_t{1} << bit;
    }
    return number;
}

// Стерео PCM16: count сэмплов тона, начиная с позиции from.
inline std::vector<std::int16_t> tone(std::int64_t from, std::int64_t count) {
    std::vector<std::int16_t> pcm(static_cast<std::size_t>(count) * sk::kAudioChannels);
    const double step = 2.0 * 3.14159265358979323846 * kToneHz / sk::kAudioRate;
    for (std::int64_t i = 0; i < count; ++i) {
        const double value = std::sin(step * static_cast<double>(from + i)) * kToneAmplitude * 32767.0;
        const auto sample = static_cast<std::int16_t>(std::lround(value));
        pcm[static_cast<std::size_t>(i) * 2] = sample;
        pcm[static_cast<std::size_t>(i) * 2 + 1] = sample;
    }
    return pcm;
}

inline std::vector<std::int64_t> sequence(std::int64_t first, std::int64_t end, std::int64_t step = 1) {
    std::vector<std::int64_t> numbers;
    for (std::int64_t n = first; n < end; n += step) numbers.push_back(n);
    return numbers;
}

inline sk::EncodeProfile profile() {
    sk::EncodeProfile p;
    p.frame = kFrame;
    p.fps = kFps;
    p.videoBitrate = 1'500'000;
    return p;
}

// Записать фрагменты так же, как это делает сеанс: кадры с заданными номерами и непрерывный звук
// до конца каждого кадра. extraSound — сэмплы тона после последнего кадра: так бывает, когда кадры
// перестали поступать раньше звука.
inline sk::RecoveryManifest record(const std::filesystem::path& folder, const std::vector<std::int64_t>& numbers,
                                   std::int64_t extraSound = 0) {
    auto video = sk::VideoEncoder::create(profile(), sk::EncoderKind::Software);
    REQUIRE(video.ok());
    auto audio = sk::AudioEncoder::create(profile().audioBitrate);
    REQUIRE(audio.ok());

    sk::RecoveryManifest manifest;
    manifest.sessionId = "test";
    manifest.outputName = "test.mp4";
    manifest.frame = kFrame;
    manifest.fps = kFps;
    auto created = sk::SegmentWriter::create(folder, manifest, audio.value()->format());
    REQUIRE(created.ok());
    sk::SegmentWriter& writer = *created.value();

    std::vector<sk::VideoPacket> pictures;
    std::vector<sk::AudioPacket> sounds;
    const auto store = [&] {
        for (sk::VideoPacket& p : pictures) REQUIRE(!writer.write(std::move(p), video.value()->format()));
        for (sk::AudioPacket& p : sounds) REQUIRE(!writer.write(std::move(p)));
        pictures.clear();
        sounds.clear();
    };
    std::int64_t fed = 0;
    for (const std::int64_t number : numbers) {
        const bool key = writer.wantsKey(number);
        REQUIRE(!video.value()->encode(scene(number), number, key, pictures));
        const std::int64_t until = sk::ticksToSamples(sk::frameToTicks(number + 1, kFps));
        const auto pcm = tone(fed, until - fed);
        REQUIRE(!audio.value()->encode(pcm.data(), static_cast<std::size_t>(until - fed), sounds));
        fed = until;
        store();
    }
    if (extraSound > 0) {
        const auto pcm = tone(fed, extraSound);
        REQUIRE(!audio.value()->encode(pcm.data(), static_cast<std::size_t>(extraSound), sounds));
        store();
    }
    REQUIRE(!video.value()->drain(pictures));
    REQUIRE(!audio.value()->drain(sounds));
    store();
    REQUIRE(!writer.finish());
    CHECK(writer.bytesWritten() > 0);
    return writer.manifest();
}

}  // namespace sktest::media
