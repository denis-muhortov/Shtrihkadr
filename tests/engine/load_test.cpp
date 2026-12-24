// Запись на полностью занятом процессоре: кадров может стать меньше, но звук и сам ролик обязаны уцелеть.
#include "../../src/engine/platform/win.h"  // первым: NOMINMAX до системных заголовков

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>

#include "../../src/engine/encode/media_reader.h"
#include "record_harness.h"
#include "tone_player.h"

using namespace sk;
using namespace rectest;

namespace {

// Потоки обычного приоритета без единого ожидания, по одному на ядро: так ведёт себя чужая тяжёлая программа.
class CpuLoad {
public:
    CpuLoad() {
        const unsigned count = std::max(2u, std::thread::hardware_concurrency());
        for (unsigned i = 0; i < count; ++i) {
            threads_.emplace_back([this] {
                volatile unsigned value = 1;
                while (!stop_) value = value * 1664525u + 1013904223u;
            });
        }
    }
    ~CpuLoad() {
        stop_ = true;
        for (auto& thread : threads_) thread.join();
    }
    CpuLoad(const CpuLoad&) = delete;
    CpuLoad& operator=(const CpuLoad&) = delete;

private:
    std::atomic<bool> stop_{false};
    std::vector<std::thread> threads_;
};

// Громкость по окнам 0,1 с.
std::vector<double> loudness(const std::vector<float>& stereo) {
    constexpr std::size_t kWindow = kAudioRate / 10 * 2;
    std::vector<double> levels;
    for (std::size_t from = 0; from + kWindow <= stereo.size(); from += kWindow) {
        double squares = 0;
        for (std::size_t i = from; i < from + kWindow; ++i) squares += static_cast<double>(stereo[i]) * stereo[i];
        levels.push_back(std::sqrt(squares / static_cast<double>(kWindow)));
    }
    return levels;
}

}  // namespace

TEST(load_recording_keeps_sound_and_picture) {
    const Dirs dirs("rec-load");
    TestWindow window(80, 80, 1200, 670);
    const sktest::TonePlayer tone;
    if (!tone.playing()) {
        std::printf("  ПРОПУСК: нет устройства вывода\n");
        return;
    }
    Harness h;
    RecordRequest r = request(window.hwnd(), dirs);
    r.audio.speaker = true;
    if (!ready(h, r) || !startRecording(h, r)) return;

    std::optional<RecordResult> result;
    std::int64_t dropped = 0;
    long long savingMs = 0;
    {
        const CpuLoad load;
        pause(26000ms);
        dropped = h.rec->status().droppedFrames;
        const auto began = std::chrono::steady_clock::now();
        result = stopAndWait(h);  // сборка тоже идёт под нагрузкой
        savingMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count();
    }
    if (!result || result->error) return;

    const auto sound = readAudio(result->file);
    REQUIRE(sound.ok());
    const auto levels = loudness(sound.value());
    REQUIRE(levels.size() > 200);
    auto sorted = levels;
    std::sort(sorted.begin(), sorted.end());
    const double usual = sorted[sorted.size() / 2];
    // Края не считаются: тон слышен не с первого сэмпла, а последнее окно неполное.
    const auto holes = std::count_if(levels.begin() + 3, levels.end() - 2, [usual](double v) { return v < usual / 2; });

    Ticks last = 0, gap = 0;
    int frames = 0;
    CHECK(!readAllFrames(result->file, [&](const Image&, Ticks at) {
        gap = std::max(gap, at - last);
        last = at;
        ++frames;
        return true;
    }));
    std::printf("      кадров %d, пропущено %lld, наибольший разрыв %.2f с, громкость %.3f, провалов звука %lld "
                "(источник замолкал %d раз), сохранение %lld мс\n",
                frames, static_cast<long long>(dropped), seconds(gap), usual, static_cast<long long>(holes),
                tone.underruns(), savingMs);
    CHECK_NEAR(seconds(result->duration), 26.0, 1.0);
    CHECK(usual > 0.05);
    CHECK_EQ(static_cast<int>(holes), 0);
    CHECK(gap < kTicksPerSecond / 2);
    CHECK(savingMs < 15'000);
}
