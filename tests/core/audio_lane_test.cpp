#include "../check.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <random>
#include <thread>
#include <vector>

#include "../../src/core/audio/audio_lane.h"

using namespace sk;

namespace {
constexpr Ticks kStart = 1000 * kTicksPerSecond;
constexpr std::size_t kBlock = 480;  // 10 мс

Ticks at(std::int64_t samples) { return kStart + samplesToTicks(samples); }
Ticks ms(std::int64_t value) { return value * kTicksPerMs; }

Timeline running() {
    Timeline t;
    t.start(kStart);
    return t;
}
struct Lane {
    AudioLane lane;
    Lane() {
        lane.setTimeline(running());
        lane.setEnabled(true, 0);
    }
};
void pushConst(AudioLane& lane, Ticks time, std::size_t frames, float v) {
    const std::vector<float> block(frames * 2, v);
    lane.push(block.data(), frames, time);
}
std::vector<float> mix(AudioLane& lane, std::int64_t start, std::size_t frames) {
    std::vector<float> out(frames * 2, 0.0f);
    lane.mixInto(start, out.data(), frames);
    return out;
}
float left(const std::vector<float>& v, std::int64_t i) { return v[static_cast<std::size_t>(i) * 2]; }
bool allNear(const std::vector<float>& v, std::int64_t from, std::int64_t to, float value) {
    for (std::int64_t i = from; i < to; ++i)
        if (std::fabs(left(v, i) - value) > 1e-5f) return false;
    return true;
}

// Поток как в записи: блоки по 10 мс, сведение порциями AAC с отставанием 200 мс. При выключенном канале устройство
// закрыто и блоков нет, после включения они приходят спустя время открытия. Позиции — отсчёты от начала часов.
struct Stream {
    Lane l;
    bool open = true;
    std::int64_t captured = 0, read = 0, wrong = 0;
    std::vector<std::pair<std::int64_t, std::int64_t>> sound;  // где в ролике обязан быть звук

    void step() {
        if (open) pushConst(l.lane, at(captured), kBlock, 0.5f);
        captured += 480;
        while (read + 1024 <= captured - 9600) {
            const auto out = mix(l.lane, read, 1024);
            for (std::int64_t i = 0; i < 1024; ++i) wrong += fits(read + i, left(out, i)) ? 0 : 1;
            read += 1024;
        }
    }
    void run(std::int64_t to) {
        while (captured < to) step();
    }
    bool fits(std::int64_t s, float v) const {  // на краях — 5 мс затухания
        for (const auto& [from, to] : sound) {
            if (s < from || s >= to) continue;
            return s < from + 240 || s >= to - 240 ? v >= 0.0f && v <= 0.50001f : std::fabs(v - 0.5f) < 1e-5f;
        }
        return v == 0.0f;
    }
    void off(std::int64_t position) {
        run(position / 480 * 480);
        l.lane.setEnabled(false, at(position));
        step();  // буфер, в котором пришлась команда, ещё доезжает
        open = false;
    }
    void on(std::int64_t position, std::int64_t opening) {
        run(position / 480 * 480);
        l.lane.setEnabled(true, at(position));
        run((position + opening) / 480 * 480);
        open = true;
    }
};
}  // namespace

TEST(audio_blocks_land_on_media_time) {
    Lane l;
    pushConst(l.lane, at(960), kBlock, 0.5f);
    const auto out = mix(l.lane, 0, 2000);
    CHECK(allNear(out, 0, 960, 0.0f));
    CHECK(allNear(out, 960, 1440, 0.5f));
    CHECK(allNear(out, 1440, 2000, 0.0f));
    CHECK_EQ(l.lane.droppedSamples(), 0);
}

TEST(audio_disabled_by_default_and_without_timeline) {
    AudioLane lane;
    pushConst(lane, kStart, kBlock, 0.5f);  // шкалы ещё нет
    lane.setTimeline(running());
    pushConst(lane, kStart, kBlock, 0.5f);  // канал не включали
    CHECK(allNear(mix(lane, 0, 960), 0, 960, 0.0f));
    CHECK_NEAR(lane.level(at(kBlock)).peak, 0.0f, 1e-6);
}

TEST(audio_jittered_blocks_are_glued_without_gaps) {
    Lane l;
    const std::int64_t jitter[] = {0, 700, -600, 300, -900, 450, 0, -200};
    for (std::int64_t i = 0; i < 8; ++i) pushConst(l.lane, at(i * 480 + jitter[i] * 1), kBlock, 0.5f);
    const auto out = mix(l.lane, 0, 8 * 480 - 32);
    CHECK(allNear(out, 0, 8 * 480 - 32, 0.5f));
}

TEST(audio_large_gap_is_silence) {
    Lane l;
    pushConst(l.lane, at(0), kBlock, 0.5f);
    pushConst(l.lane, at(4800), kBlock, 0.5f);
    const auto out = mix(l.lane, 0, 6000);
    CHECK(allNear(out, 0, 480, 0.5f));
    CHECK(allNear(out, 480, 4800, 0.0f));
    CHECK(allNear(out, 4800, 5280, 0.5f));
}

TEST(audio_block_is_cut_at_pause_with_fade) {
    Lane l;
    Timeline t = running();
    t.pause(at(1000));
    l.lane.setTimeline(t);
    pushConst(l.lane, at(480), 960, 0.5f);  // [480, 1440), пауза на 1000
    const auto out = mix(l.lane, 0, 2000);
    CHECK(allNear(out, 480, 1000 - 240, 0.5f));
    CHECK_NEAR(left(out, 999), 0.0f, 1e-6);
    CHECK_NEAR(left(out, 880), 0.25f, 0.01);
    CHECK(allNear(out, 1000, 2000, 0.0f));
}

TEST(audio_resume_continues_without_hidden_interval) {
    Lane l;
    pushConst(l.lane, at(0), 960, 0.5f);
    Timeline t = running();
    t.pause(at(960));
    l.lane.setTimeline(t);
    pushConst(l.lane, at(48'000), 960, 0.9f);  // внутри паузы
    t.resume(at(96'000));
    l.lane.setTimeline(t);
    pushConst(l.lane, at(96'000 - 480), 960, 0.3f);  // половина до продолжения
    const auto out = mix(l.lane, 0, 2400);
    CHECK(allNear(out, 0, 720, 0.5f));
    CHECK_NEAR(left(out, 959), 0.0f, 1e-6);
    CHECK_NEAR(left(out, 960), 0.0f, 1e-6);
    CHECK(allNear(out, 1200, 1440, 0.3f));
    CHECK(allNear(out, 1440, 2400, 0.0f));
}

TEST(audio_pause_known_late_removes_hidden_sound) {
    Lane l;
    pushConst(l.lane, at(0), 1920, 0.5f);
    Timeline t = running();
    t.pause(at(1000));
    l.lane.setTimeline(t);
    t.resume(at(5000));
    l.lane.setTimeline(t);
    const auto out = mix(l.lane, 0, 2400);
    CHECK(allNear(out, 0, 760, 0.5f));
    CHECK(allNear(out, 1000, 2400, 0.0f));
}

TEST(audio_disable_cuts_late_buffers) {
    Lane l;
    pushConst(l.lane, at(0), kBlock, 0.5f);
    l.lane.setEnabled(false, at(700));
    pushConst(l.lane, at(480), 960, 0.5f);  // пришёл после команды
    const auto out = mix(l.lane, 0, 2000);
    CHECK(allNear(out, 0, 460, 0.5f));
    CHECK_NEAR(left(out, 699), 0.0f, 1e-6);
    CHECK(allNear(out, 700, 2000, 0.0f));
}

TEST(audio_disable_backdated_erases_placed_sound) {
    Lane l;
    pushConst(l.lane, at(0), 4800, 0.5f);
    l.lane.setEnabled(false, at(1000));
    const auto out = mix(l.lane, 0, 5000);
    CHECK(allNear(out, 0, 760, 0.5f));
    CHECK(allNear(out, 1000, 5000, 0.0f));
}

TEST(audio_reenable_starts_exactly_with_fade_in) {
    Lane l;
    l.lane.setEnabled(false, at(0));
    l.lane.setEnabled(true, at(1000));
    pushConst(l.lane, at(960), 960, 0.5f);
    const auto out = mix(l.lane, 0, 2000);
    CHECK(allNear(out, 0, 1001, 0.0f));
    CHECK_NEAR(left(out, 1120), 0.25f, 0.01);
    CHECK(allNear(out, 1240, 1920, 0.5f));
}

// Канал включили через 37 мс после начала импульса, устройство открылось ещё через 150 мс. Импульс 50–250 мс.
TEST(audio_pulse_cut_by_reopening_stays_in_place) {
    Lane l;
    l.lane.setEnabled(false, at(0));
    l.lane.setEnabled(true, at(1776));
    for (std::int64_t from = 8976; from < 12000; from += 432) pushConst(l.lane, at(from), 432, 0.5f);
    for (std::int64_t from = 12000; from < 14400; from += 480) pushConst(l.lane, at(from), 480, 0.0f);
    const auto out = mix(l.lane, 0, 14400);
    CHECK(allNear(out, 0, 8977, 0.0f));  // начала импульса нет, и ничего не придумано
    CHECK_NEAR(left(out, 9096), 0.25f, 0.01);  // первый звук нарастает, а не щёлкает
    CHECK(allNear(out, 9216, 12000, 0.5f));
    CHECK(allNear(out, 12000, 14400, 0.0f));  // конец импульса там же, где был в источнике
    CHECK_EQ(l.lane.droppedSamples(), 0);
}

TEST(audio_late_device_after_pause_fades_in) {
    Lane l;
    Timeline t = running();
    pushConst(l.lane, at(0), 4800, 0.5f);
    t.pause(at(4800));
    l.lane.setTimeline(t);
    t.resume(at(48000));
    l.lane.setTimeline(t);
    pushConst(l.lane, at(48000 + 2400), 2400, 0.5f);
    const auto out = mix(l.lane, 0, 9600);
    CHECK(allNear(out, 4800, 7201, 0.0f));
    CHECK_NEAR(left(out, 7320), 0.25f, 0.01);
    CHECK(allNear(out, 7440, 9600, 0.5f));
}

// Быстрое выключение до первого звука не оставляет лишнего провала на том же месте.
TEST(audio_forgotten_entrance_does_not_dip) {
    Lane l;
    l.lane.setEnabled(false, at(0));
    l.lane.setEnabled(true, at(1000));
    pushConst(l.lane, at(3000), 480, 0.5f);
    l.lane.setEnabled(false, at(2000));
    l.lane.setEnabled(true, at(2500));
    pushConst(l.lane, at(2500), 2400, 0.5f);
    CHECK(allNear(mix(l.lane, 0, 4900), 2740, 4900, 0.5f));
}

TEST(audio_gain_and_level) {
    Lane l;
    l.lane.setGain(0.5f);
    for (int i = 0; i < 10; ++i) pushConst(l.lane, at(i * 480), kBlock, 0.8f);
    CHECK_NEAR(l.lane.level(at(10 * 480)).peak, 0.4f, 1e-5);
    CHECK_NEAR(l.lane.level(at(10 * 480)).rms, 0.4f, 1e-4);
    CHECK(!l.lane.level(at(10 * 480)).clipped);
    CHECK(allNear(mix(l.lane, 0, 480), 0, 480, 0.4f));
    l.lane.setGain(5.0f);  // ограничивается 2
    for (int i = 10; i < 20; ++i) pushConst(l.lane, at(i * 480), kBlock, 0.8f);
    CHECK_NEAR(l.lane.level(at(20 * 480)).peak, 1.6f, 1e-5);
    CHECK(l.lane.level(at(20 * 480)).clipped);
    for (int i = 20; i < 30; ++i) pushConst(l.lane, at(i * 480), kBlock, 0.0f);
    CHECK_NEAR(l.lane.level(at(30 * 480)).peak, 0.0f, 1e-6);  // пик старше 50 мс забыт
    pushConst(l.lane, at(30 * 480), kBlock, 0.3f);
    l.lane.setEnabled(false, at(31 * 480));
    CHECK_NEAR(l.lane.level(at(31 * 480)).peak, 0.0f, 1e-6);
}

TEST(audio_level_falls_silent_when_blocks_stop) {
    Lane l;
    pushConst(l.lane, at(0), kBlock, 0.8f);
    CHECK_NEAR(l.lane.level(at(kBlock) + ms(250)).peak, 0.8f, 1e-5);  // короткая задержка буфера не мигает
    CHECK_NEAR(l.lane.level(at(kBlock) + ms(301)).peak, 0.0f, 1e-6);
    pushConst(l.lane, at(48000), kBlock, 0.5f);  // устройство вернулось
    CHECK_NEAR(l.lane.level(at(48000 + 480)).peak, 0.5f, 1e-5);
}

TEST(audio_read_data_is_forgotten_and_late_data_dropped) {
    Lane l;
    pushConst(l.lane, at(0), 960, 0.5f);
    CHECK(allNear(mix(l.lane, 0, 960), 0, 960, 0.5f));
    CHECK(allNear(mix(l.lane, 0, 960), 0, 960, 0.0f));
    mix(l.lane, 960, 960);
    pushConst(l.lane, at(960), 1440, 0.5f);  // первые 960 уже прочитаны
    CHECK_EQ(l.lane.droppedSamples(), 960);
    CHECK(allNear(mix(l.lane, 1920, 480), 0, 480, 0.5f));
}

TEST(audio_capacity_is_limited) {
    Lane l;
    pushConst(l.lane, at(0), kBlock, 0.5f);
    pushConst(l.lane, at(AudioLane::kCapacitySamples + 4800), kBlock, 0.9f);
    CHECK_EQ(l.lane.droppedSamples(), static_cast<std::int64_t>(kBlock));
    const auto out = mix(l.lane, 0, 9600);
    CHECK(allNear(out, 0, 480, 0.5f));
    CHECK(allNear(out, 480, 9600, 0.0f));
    pushConst(l.lane, at(9600), kBlock, 0.25f);  // после чтения дорожка работает дальше
    CHECK(allNear(mix(l.lane, 9600, 480), 0, 480, 0.25f));
}

TEST(audio_new_recording_resets_the_lane) {
    Lane l;
    pushConst(l.lane, at(4800), kBlock, 0.5f);
    Timeline next;
    next.start(at(96'000));
    l.lane.setTimeline(next);
    pushConst(l.lane, at(96'000), kBlock, 0.25f);
    const auto out = mix(l.lane, 0, 9600);
    CHECK(allNear(out, 0, 480, 0.25f));
    CHECK(allNear(out, 480, 9600, 0.0f));
}

// Синус 440 Гц, 60 с, часы устройства уходят на 200 ppm, метки дрожат на ±3 мс.
TEST(audio_drift_and_jitter_keep_sync_without_clicks) {
    for (const double ppm : {200.0, -200.0}) {
        Lane l;
        std::mt19937 random(7);
        const double rate = 48'000.0 * (1.0 + ppm * 1e-6);
        const std::int64_t blocks = static_cast<std::int64_t>(60.0 * rate / kBlock);
        std::vector<float> result;
        std::vector<float> block(kBlock * 2);
        std::int64_t read = 0;
        std::int64_t device = 0;
        for (std::int64_t b = 0; b < blocks; ++b) {
            const double captured = static_cast<double>(device) / rate;
            for (std::size_t i = 0; i < kBlock; ++i, ++device) {
                const double phase = 2.0 * std::numbers::pi * 440.0 * static_cast<double>(device) / 48'000.0;
                block[i * 2] = static_cast<float>(0.5 * std::sin(phase));
                block[i * 2 + 1] = device % 480'000 >= 240'000 && device % 480'000 < 240'096 ? 1.0f : 0.0f;
            }
            const Ticks jitter = static_cast<Ticks>(random() % 60'001) - ms(3);
            const Ticks time = kStart + static_cast<Ticks>(captured * static_cast<double>(kTicksPerSecond)) + jitter;
            l.lane.push(block.data(), kBlock, std::max(time, kStart));
            const std::int64_t ready = static_cast<std::int64_t>(captured * 48'000) - 9600;
            while (read + 480 <= ready) {
                const auto part = mix(l.lane, read, 480);
                result.insert(result.end(), part.begin(), part.end());
                read += 480;
            }
        }
        const std::int64_t total = static_cast<std::int64_t>(result.size() / 2);
        CHECK(total > 59 * 48'000);
        float worstStep = 0;
        for (std::int64_t i = 1; i < total; ++i)
            worstStep = std::max(worstStep, std::fabs(left(result, i) - left(result, i - 1)));
        CHECK(worstStep < 0.04f);  // собственный шаг синуса — около 0.029
        int pulses = 0;
        for (std::int64_t i = 1; i < total; ++i) {
            const bool edge = result[static_cast<std::size_t>(i) * 2 + 1] >= 0.5f &&
                              result[static_cast<std::size_t>(i - 1) * 2 + 1] < 0.5f;
            if (!edge) continue;
            const double expected = (240'000.0 + 480'000.0 * pulses) / rate * 48'000.0;
            // Требование — 20 мс; без коррекции ушло бы 12 мс, поэтому граница строже: 5 мс.
            CHECK(std::fabs(static_cast<double>(i) - expected) < 240.0);
            ++pulses;
        }
        CHECK_EQ(pulses, 6);
        CHECK_EQ(l.lane.droppedSamples(), 0);
    }
}

TEST(audio_push_and_mix_from_two_threads) {
    Lane l;
    std::thread writer([&] {
        for (int i = 0; i < 3000; ++i) {
            pushConst(l.lane, at(i * 480), kBlock, 0.5f);
            if (i % 500 == 0) l.lane.setGain(1.0f);
        }
    });
    std::thread reader([&] {
        for (int i = 0; i < 3000; ++i) {
            for (const float v : mix(l.lane, i * 480, 480))
                if (v < 0.0f || v > 0.5f) { CHECK(false); return; }
            (void)l.lane.level(at(i * 480));
            (void)l.lane.droppedSamples();
        }
    });
    writer.join();
    reader.join();
}

TEST(audio_enabled_after_long_silence_is_heard) {
    for (const std::int64_t seconds : {1, 9, 11, 35, 300}) {
        for (const std::int64_t opening : {0, 7200}) {
            Stream s;
            s.off(0);
            const std::int64_t on = seconds * 48'000 + 123;
            const std::int64_t first = opening == 0 ? on : (on + opening) / 480 * 480;  // открытие — целыми блоками
            s.sound = {{first, on + 96'000}};
            s.on(on, opening);
            s.off(on + 96'000);
            s.run(on + 144'000);
            CHECK_EQ(s.wrong, 0);
        }
    }
}

TEST(audio_repeated_switching_keeps_every_interval) {
    Stream s;
    std::int64_t position = 48'000;
    s.sound = {{0, position}};
    s.off(position);
    // Паузы от долей секунды до 20 с: короче и длиннее вместимости дорожки.
    for (const std::int64_t gap : {4800, 480'000 + 7, 20 * 48'000, 960, 11 * 48'000, 48'000}) {
        const std::int64_t on = position + gap + 31;
        position = on + 24'000 + 17;
        s.sound.emplace_back(on, position);
        s.on(on, 0);
        s.off(position);
    }
    s.run(position + 48'000);
    CHECK_EQ(s.wrong, 0);
    CHECK_EQ(s.l.lane.droppedSamples(), 0);
}

TEST(audio_enabled_on_pause_is_heard_after_resume) {
    for (const std::int64_t paused : {24'000, 30 * 48'000}) {
        AudioLane lane;
        Timeline t = running();
        lane.setTimeline(t);
        t.pause(at(96'000));
        lane.setTimeline(t);
        lane.setEnabled(true, at(100'000));  // команда на паузе, устройство откроется при продолжении
        t.resume(at(96'000 + paused));
        lane.setTimeline(t);
        for (std::int64_t from = 0; from < 9600; from += 480) pushConst(lane, at(96'000 + paused + from), kBlock, 0.5f);
        mix(lane, 0, 96'000);
        const auto out = mix(lane, 96'000, 9600);
        CHECK(allNear(out, 240, 9600, 0.5f));
    }
}

TEST(audio_enabled_before_timeline_starts_is_heard) {
    AudioLane lane;
    lane.setEnabled(true, at(-4800));  // ждём первый кадр
    pushConst(lane, at(-960), kBlock, 0.5f);
    lane.setTimeline(running());
    pushConst(lane, at(-240), 960, 0.5f);
    CHECK(allNear(mix(lane, 0, 960), 0, 720, 0.5f));
}

TEST(audio_receiving_needs_enabled_channel_and_fresh_blocks) {
    Lane l;
    CHECK(!l.lane.receiving(at(0)));
    pushConst(l.lane, at(0), kBlock, 0.0f);  // тишина — тоже сигнал устройства
    CHECK(l.lane.receiving(at(kBlock) + ms(500)));
    CHECK(!l.lane.receiving(at(kBlock) + ms(501)));
    l.lane.setEnabled(false, at(kBlock));
    CHECK(!l.lane.receiving(at(kBlock)));
    l.lane.setEnabled(true, at(2 * kBlock));
    CHECK(!l.lane.receiving(at(2 * kBlock)));  // свежи только блоки до выключения: устройство ещё не открыто
    pushConst(l.lane, at(2 * kBlock), kBlock, 0.5f);
    CHECK(l.lane.receiving(at(3 * kBlock)));
}

// Время первого блока после открытия устройства — для журнала «сколько прошло от команды».
TEST(audio_first_block_time_is_reported_once_per_opening) {
    Lane l;
    pushConst(l.lane, at(0), kBlock, 0.5f);
    l.lane.awaitBlock();
    CHECK_EQ(l.lane.firstBlock(), 0);
    pushConst(l.lane, at(4800), kBlock, 0.5f);
    pushConst(l.lane, at(5280), kBlock, 0.5f);
    CHECK_EQ(l.lane.firstBlock(), at(4800));
}

TEST(audio_soft_limit_is_transparent_below_threshold) {
    std::vector<float> v{0.0f, 0.5f, -0.75f, 0.8f, 1.5f, -3.0f, 100.0f, -0.9f};
    softLimit(v.data(), v.size() / 2);
    CHECK_EQ(v[0], 0.0f);
    CHECK_EQ(v[1], 0.5f);
    CHECK_EQ(v[2], -0.75f);
    CHECK_EQ(v[3], 0.8f);
    CHECK(v[4] > 0.9f && v[4] <= 1.0f);
    CHECK(v[5] >= -1.0f && v[5] < -0.95f);
    CHECK(v[6] <= 1.0f);
    CHECK(v[7] > -0.9f && v[7] < -0.8f);
}

TEST(audio_soft_limit_is_monotonic) {
    float previous = -2.0f;
    for (int i = -3000; i <= 3000; ++i) {
        float pair[2] = {static_cast<float>(i) / 1000.0f, std::numeric_limits<float>::quiet_NaN()};
        softLimit(pair, 1);
        CHECK(pair[0] >= previous && pair[0] >= -1.0f && pair[0] <= 1.0f);
        CHECK_EQ(pair[1], 0.0f);
        previous = pair[0];
    }
}

TEST(audio_pcm16_conversion) {
    const float in[] = {0.0f, 1.0f, -1.0f, 2.0f, -2.0f, 0.5f, std::numeric_limits<float>::quiet_NaN()};
    std::int16_t out[7] = {};
    toPcm16(in, out, 7);
    CHECK_EQ(out[0], 0);
    CHECK_EQ(out[1], 32767);
    CHECK_EQ(out[2], -32767);
    CHECK_EQ(out[3], 32767);
    CHECK_EQ(out[4], -32767);
    CHECK_EQ(out[5], 16384);
    CHECK_EQ(out[6], 0);
}
