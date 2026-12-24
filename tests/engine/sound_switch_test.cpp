// Выключение и включение звука посреди записи: вспышка окна и импульс играют одновременно, а канал включают
// до импульса, во время него и после. Видно, что из импульса попало в ролик и на своём ли оно месте.
#include "../../src/engine/platform/win.h"  // первым: NOMINMAX до системных заголовков

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <optional>
#include <vector>

#include "../../src/engine/audio/wasapi_stream.h"
#include "../../src/engine/encode/media_reader.h"
#include "../../src/engine/platform/clock.h"
#include "../../src/engine/platform/precise_wait.h"
#include "record_harness.h"
#include "tone_player.h"

using namespace sk;
using namespace rectest;

namespace {

constexpr std::int64_t kMs = 48;                 // отсчётов в миллисекунде
constexpr std::int64_t kLead = 1500 * kMs;       // тишина до первого импульса
constexpr std::int64_t kEvery = 1600 * kMs;
constexpr std::int64_t kPulse = 200 * kMs;
constexpr std::int64_t kOffBefore = 700 * kMs;   // за сколько до импульса звук выключают
constexpr std::int64_t kMark = -650 * kMs, kMarkLength = 100 * kMs;  // метка перед импульсом: звучит, пока канал выключен
constexpr float kLoud = 0.05f;

float pulses(std::uint64_t frame) {
    const auto at = static_cast<std::int64_t>(frame) - kLead;
    const auto within = [at](std::int64_t from, std::int64_t length) {
        return at >= from && (at - from) % kEvery < length;
    };
    return within(0, kPulse) || within(kMark, kMarkLength) ? sktest::sine(frame, 1000.0) : 0.0f;
}

struct Sound { double from = 0, to = 0; };  // секунды ролика

// Громкие участки, разделённые тишиной не короче 50 мс.
std::vector<Sound> soundsOf(const std::vector<float>& stereo) {
    std::vector<Sound> found;
    for (std::size_t i = 0; i * 2 < stereo.size(); ++i) {
        if (std::fabs(stereo[i * 2]) < kLoud) continue;
        const double at = static_cast<double>(i) / kAudioRate;
        if (found.empty() || at - found.back().to > 0.05) found.push_back({at, at});
        found.back().to = at;
    }
    return found;
}

std::vector<double> flashesOf(const std::filesystem::path& file) {
    std::vector<double> found;
    bool white = false;
    CHECK(!readAllFrames(file, [&](const Image& frame, Ticks at) {
        const bool now = frame.row(frame.size.h / 2)[frame.size.w / 2 * 4 + 1] > 128;
        if (now && !white) found.push_back(seconds(at));
        white = now;
        return true;
    }));
    return found;
}

// Сколько проходит от команды до первого записанного звука, худшее из нескольких раз. Пусто, если устройство не открылось.
std::optional<double> openingTime(int times, double* average = nullptr) {
    Ticks worst = 0, sum = 0;
    for (int i = 0; i < times; ++i) {
        std::atomic<Ticks> first{0};
        const Ticks asked = now();
        auto stream = WasapiStream::open(
            AudioFlow::Output, "",
            [&first](const float*, std::size_t, Ticks captured) {
                Ticks none = 0;
                first.compare_exchange_strong(none, captured);
            },
            [](Error) {});
        if (!stream || !Harness::until([&] { return first != 0; }, 2s)) return std::nullopt;
        const Ticks lost = first - asked;
        CHECK(lost > -20 * kTicksPerMs);
        worst = std::max(worst, lost);
        sum += lost;
    }
    if (average) *average = seconds(sum) / times;
    return seconds(worst);
}

}  // namespace

TEST(sound_switch_keeps_pulses_in_place) {
    const Dirs dirs("rec-sound-switch");
    TestWindow window(80, 80, 640, 360, TestWindow::Surface::Solid, 0x000000);
    const sktest::TonePlayer player(pulses);
    if (!player.playing()) {
        std::printf("  ПРОПУСК: нет устройства вывода\n");
        return;
    }
    const auto opening = openingTime(4);
    REQUIRE(opening.has_value());
    // Второе открытие бывает медленнее первого: занятая машина, беспроводные наушники.
    const double reserve = *opening * 1.5 + 0.02;
    std::printf("      устройство открывается за %.0f мс\n", *opening * 1000);
    Harness h;
    RecordRequest r = request(window.hwnd(), dirs);
    r.audio.speaker = true;
    r.video.fps = 60;  // начало вспышки известно с точностью до кадра
    if (!ready(h, r) || !startRecording(h, r)) return;

    // Команда «включить» относительно начала импульса, мс. Между ними — обычные импульсы для сравнения.
    const int commands[] = {-500, -120, 20, 80, 140, 320};
    const std::int64_t first = (player.heard() - kLead + kOffBefore) / kEvery + 1;
    std::multimap<std::int64_t, std::function<void()>> plan;
    const int total = static_cast<int>(std::size(commands)) * 2 + 1;
    for (int i = 0; i < total; ++i) {
        const std::int64_t pulse = kLead + (first + i) * kEvery;
        plan.emplace(pulse, [&] { window.recolor(0xFFFFFF); });
        plan.emplace(pulse + kPulse, [&] { window.recolor(0x000000); });
        if (i % 2 == 0) continue;
        plan.emplace(pulse - kOffBefore, [&] { h.rec->setSpeaker(false); });
        plan.emplace(pulse + commands[i / 2] * kMs, [&] { h.rec->setSpeaker(true); });
    }
    const Ticks deadline = now() + 60 * kTicksPerSecond;
    for (const auto& [frame, action] : plan) {
        while (player.heard() < frame && now() < deadline) preciseSleep(kTicksPerMs);
        action();
    }
    REQUIRE(now() < deadline);
    pause(700ms);
    const auto result = stopAndWait(h);
    if (!result || result->error) return;

    const auto audio = readAudio(result->file);
    REQUIRE(audio.ok());
    const auto sounds = soundsOf(audio.value());
    const auto flashes = flashesOf(result->file);
    REQUIRE(static_cast<int>(flashes.size()) == total);
    const auto soundAt = [&](double flash) -> const Sound* {
        for (const Sound& s : sounds) {
            if (s.from > flash - 0.2 && s.from < flash + 0.6) return &s;
        }
        return nullptr;
    };
    // Самый громкий отсчёт участка, секунды ролика.
    const auto peakOf = [&](double from, double to) {
        float peak = 0;
        const auto first = static_cast<std::size_t>(std::max(from, 0.0) * kAudioRate);
        const auto last = std::min(static_cast<std::size_t>(std::max(to, 0.0) * kAudioRate), audio.value().size() / 2);
        for (std::size_t k = first; k < last; ++k) peak = std::max(peak, std::fabs(audio.value()[k * 2]));
        return peak;
    };
    std::vector<double> usual;
    for (int i = 0; i < total; i += 2) {
        const Sound* s = soundAt(flashes[static_cast<std::size_t>(i)]);
        CHECK(s != nullptr);
        if (!s) continue;
        usual.push_back(s->from - flashes[static_cast<std::size_t>(i)]);
        CHECK(std::fabs(usual.back()) <= 0.1);       // цель синхронизации для целого импульса
        CHECK_NEAR(s->to - s->from, 0.2, 0.012);
        CHECK(i == 0 || peakOf(flashes[static_cast<std::size_t>(i)] - 0.62, flashes[static_cast<std::size_t>(i)] - 0.5) > kLoud);
    }
    REQUIRE(!usual.empty());
    std::sort(usual.begin(), usual.end());
    const double base = usual[usual.size() / 2];
    std::printf("      обычный импульс: %.0f мс после вспышки (от %.0f до %.0f), источник замолкал %d раз\n", base * 1000,
                usual.front() * 1000, usual.back() * 1000, player.underruns());

    for (int i = 1; i < total; i += 2) {
        const int command = commands[i / 2];
        const double flash = flashes[static_cast<std::size_t>(i)];
        const Sound* s = soundAt(flash);
        // Метка звучала, пока канал был выключен: в ролике её нет, накопленное не проигрывается.
        CHECK(peakOf(flash + base - 0.68, flash + base + std::min(command / 1000.0, 0.0) - 0.03) < 0.005f);
        if (!s) {
            std::printf("      включение на %+d мс: импульса в ролике нет\n", command);
            CHECK(command / 1000.0 + reserve > 0.2);  // к концу импульса устройство могло ещё не открыться
            continue;
        }
        std::printf("      включение на %+d мс: начало %.0f мс, длина %.0f мс, конец %.0f мс\n", command,
                    (s->from - flash) * 1000, (s->to - s->from) * 1000, (s->to - flash) * 1000);
        CHECK(command < 200);
        CHECK_NEAR(s->to - flash, base + 0.2, 0.05);           // остаток на своём месте, дорожка не сдвинута
        CHECK(s->from - flash >= command / 1000.0 - 0.04);     // до команды ничего не слышно
        if (command / 1000.0 + reserve < 0) CHECK_NEAR(s->to - s->from, 0.2, 0.012);
    }
}

TEST(sound_device_opening_time) {
    const sktest::TonePlayer tone;
    if (!tone.playing()) {
        std::printf("  ПРОПУСК: нет устройства вывода\n");
        return;
    }
    double average = 0;
    const auto worst = openingTime(8, &average);
    REQUIRE(worst.has_value());
    std::printf("      от команды до первого записанного звука: в среднем %.0f мс, худшее %.0f мс\n", average * 1000,
                *worst * 1000);
    CHECK(*worst < 1.0);
}
