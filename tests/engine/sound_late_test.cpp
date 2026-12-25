// Звук, включённый посреди записи: старт без него, включение позже вместимости дорожки (10 с) и после границ
// фрагментов, выключение и повторное включение. Тон играет всё время: в ролике он только во включённые промежутки.
#include "../../src/engine/platform/win.h"  // первым: NOMINMAX до системных заголовков

#include <cmath>
#include <cstdio>
#include <vector>

#include "../../src/engine/encode/media_reader.h"
#include "record_harness.h"
#include "tone_player.h"

using namespace sk;
using namespace rectest;

namespace {

struct Heard { double from = 0, to = 0; };  // секунды ролика

// Громкие участки, разделённые тишиной не короче 50 мс.
std::vector<Heard> heardIn(const std::vector<float>& stereo) {
    std::vector<Heard> found;
    for (std::size_t i = 0; i * 2 < stereo.size(); ++i) {
        if (std::fabs(stereo[i * 2]) < 0.05f) continue;
        const double at = static_cast<double>(i) / kAudioRate;
        if (found.empty() || at - found.back().to > 0.05) found.push_back({at, at});
        found.back().to = at;
    }
    return found;
}

}  // namespace

TEST(sound_enabled_late_is_recorded) {
    const Dirs dirs("rec-sound-late");
    TestWindow window(80, 80, 640, 360);
    const sktest::TonePlayer tone;
    if (!tone.playing()) {
        std::printf("  ПРОПУСК: нет устройства вывода\n");
        return;
    }
    Harness h;
    RecordRequest r = request(window.hwnd(), dirs);
    r.audio.speaker = false;
    if (!ready(h, r) || !startRecording(h, r)) return;

    const auto waitTime = [&](double at) {
        return Harness::until([&] { return seconds(h.rec->status().duration) >= at; }, 30s);
    };
    // Переключить и вернуть время команды по шкале ролика.
    const auto turn = [&](bool on) {
        const double at = seconds(h.rec->status().duration);
        h.rec->setSpeaker(on);
        return at;
    };
    const double switches[] = {12.0, 14.5, 16.5, 19.0};  // включить, выключить, включить, выключить
    std::vector<double> commands;
    bool on = false;
    for (const double at : switches) {
        REQUIRE(waitTime(at));
        CHECK_EQ(h.rec->status().speakerLive, on);
        on = !on;
        commands.push_back(turn(on));
        CHECK_EQ(h.rec->status().speaker, on);
        if (on) CHECK(Harness::until([&] { return h.rec->status().speakerLive; }, 2s));
        else CHECK(!h.rec->status().speakerLive);
        CHECK(!h.rec->status().speakerFailed);
    }
    REQUIRE(waitTime(20.5));
    const auto result = stopAndWait(h);
    if (!result || result->error) return;

    const auto audio = readAudio(result->file);
    REQUIRE(audio.ok());
    CHECK(audio.value().size() / 2 >= 20u * kAudioRate);
    const auto heard = heardIn(audio.value());
    for (const Heard& s : heard) std::printf("      тон в ролике: %.3f–%.3f с\n", s.from, s.to);
    REQUIRE(heard.size() == 2);
    for (std::size_t i = 0; i < 2; ++i) {
        const double from = commands[i * 2], to = commands[i * 2 + 1];
        std::printf("      команды: %.3f–%.3f с\n", from, to);
        // Начало позже команды на время открытия устройства (его предел — в sound_device_opening_time).
        CHECK(heard[i].from >= from - 0.1 && heard[i].from <= from + 1.0);
        CHECK(heard[i].to >= to - 0.2 && heard[i].to <= to + 0.1);
    }
}
