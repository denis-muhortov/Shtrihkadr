// Дескрипторы не должны копиться от записи к записи: программа живёт в трее неделями.
#include "../../src/engine/capture/frame_source.h"
#include "../../src/engine/encode/encoders.h"
#include "../../src/engine/encode/media_reader.h"
#include "../../src/engine/record/support.h"
#include "../../src/engine/render/pointer_tracker.h"
#include "../../src/engine/shot/shot_service.h"
#include "handle_count.h"
#include "record_harness.h"
#include "stand.h"

using namespace sk;
using namespace rectest;
using handletest::steady;

TEST(handles_graphics_device_is_released) {
    CHECK(steady("устройство графики", [] { return GraphicsDevice::create().ok(); }));
}

TEST(handles_capture_is_released) {
    if (!FrameSource::supported()) {
        std::printf("  ПРОПУСК: нет Windows.Graphics.Capture\n");
        return;
    }
    TestWindow window(80, 80, 480, 360);
    auto device = GraphicsDevice::create();
    REQUIRE(device.ok());
    CHECK(steady("снимок окна на одном устройстве", [&] {
        return captureOnce(device.value(), CaptureTarget::ofWindow(window.hwnd())).ok();
    }));
    CHECK(steady("снимок окна на новом устройстве", [&] {
        auto own = GraphicsDevice::create();
        return own.ok() && captureOnce(own.value(), CaptureTarget::ofWindow(window.hwnd())).ok();
    }));
}

TEST(handles_encoders_are_released) {
    const EncodeProfile profile = record::encodeProfile({480, 360}, VideoSettings{});
    CHECK(steady("кодировщик видео", [&] {
        auto encoder = VideoEncoder::create(profile, EncoderKind::Software);
        if (!encoder) return false;
        std::vector<VideoPacket> packets;
        Image frame({480, 360});
        for (int i = 0; i < 5; ++i) (void)encoder.value()->encode(frame, i, i == 0, packets);
        (void)encoder.value()->drain(packets);
        return !packets.empty();
    }));
    CHECK(steady("кодировщик звука", [&] {
        auto encoder = AudioEncoder::create(profile.audioBitrate);
        if (!encoder) return false;
        std::vector<AudioPacket> packets;
        const std::vector<std::int16_t> silence(static_cast<std::size_t>(48000) * 2);
        (void)encoder.value()->encode(silence.data(), 48000, packets);
        (void)encoder.value()->drain(packets);
        return !packets.empty();
    }));
}

// Аппаратный кодировщик активирует драйвер видеокарты: программный о нём ничего не говорит.
TEST(handles_hardware_encoder_is_released) {
    const EncodeProfile profile = record::encodeProfile({1204, 680}, VideoSettings{});
    {
        const auto first = VideoEncoder::create(profile, EncoderKind::Hardware);
        if (!first) {
            std::printf("  ПРОПУСК: аппаратный кодировщик не открывается, код %d, 0x%08X\n",
                        static_cast<int>(first.error().code), static_cast<unsigned>(first.error().native));
            return;
        }
        std::printf("  %s\n", first.value()->identity().name.c_str());
    }
    const auto once = [&](int frames) {
        auto encoder = VideoEncoder::create(profile, EncoderKind::Hardware);
        if (!encoder) return false;
        std::vector<VideoPacket> packets;
        Image frame({1204, 680});
        for (int i = 0; i < frames; ++i) (void)encoder.value()->encode(frame, i, i == 0, packets);
        (void)encoder.value()->drain(packets);
        return frames == 0 || !packets.empty();
    };
    CHECK(steady("аппаратный кодировщик: открыть и закрыть", [&] { return once(0); }, 20));
    CHECK(steady("аппаратный кодировщик: пять кадров", [&] { return once(5); }, 20));
}

TEST(handles_recording_cycles_are_released) {
    const Dirs dirs("handles-record");
    TestWindow window(80, 80, 480, 360);
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r)) return;
    std::filesystem::path last;
    CHECK(steady("запись", [&] {
        if (!startRecording(h, r)) return false;
        pause(400ms);
        const auto result = stopAndWait(h);
        if (!result || result->error) return false;
        last = result->file;
        return true;
    }));
    CHECK(steady("чтение готового ролика", [&] { return readFrameAt(last, 0).ok(); }));
}

// Программа проверяет источник и звук перед каждой записью и ставит её на паузу: это отдельные пути.
TEST(handles_check_and_pause_are_released) {
    if (!sktest::microphoneAllowed()) return;
    const Dirs dirs("handles-check");
    TestWindow window(80, 80, 480, 360);
    Harness h;
    RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r)) return;
    CHECK(steady("проверка перед записью", [&] { return !h.rec->check(r).error; }));
    RecordRequest sound = r;
    sound.audio.speaker = true;
    sound.audio.microphone = true;
    CHECK(steady("проверка перед записью со звуком", [&] { return !h.rec->check(sound).error; }));
    CHECK(steady("запись со звуком и паузой", [&] {
        if (!startRecording(h, sound)) return false;
        pause(300ms);
        CHECK(h.rec->pause().accepted);
        pause(100ms);
        CHECK(h.rec->resume().accepted);
        pause(300ms);
        const auto result = stopAndWait(h);
        h.rec->waitFinished();
        return result && !result->error;
    }, 20));
}

// Без звука запись идёт другим путём: дорожку заполняет тишина, а не устройства.
TEST(handles_silent_recording_with_pause_is_released) {
    const Dirs dirs("handles-silent");
    TestWindow window(80, 80, 480, 360);
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r)) return;
    CHECK(steady("проверка и запись без звука с паузой", [&] {
        if (h.rec->check(r).error || !startRecording(h, r)) return false;
        pause(300ms);
        CHECK(h.rec->pause().accepted);
        pause(100ms);
        CHECK(h.rec->resume().accepted);
        pause(300ms);
        const auto result = stopAndWait(h);
        h.rec->waitFinished();
        return result && !result->error;
    }, 20));
}

TEST(handles_pointer_hooks_are_released) {
    PointerSettings settings;
    settings.clicks = true;
    settings.shortcuts = true;
    settings.allowedShortcuts = {knownShortcutHints().front().id};
    const auto tracker = PointerTracker::create();
    REQUIRE(tracker != nullptr);
    tracker->setOptions(settings);
    CHECK(steady("слежение за мышью и клавишами", [&] {
        tracker->start();
        ::Sleep(30);
        tracker->stop();
        return true;
    }));
}

TEST(handles_shots_are_released) {
    TestWindow window(80, 80, 480, 360);
    Harness h;
    auto shots = ShotService::create(h.rec.get());
    REQUIRE(shots.ok());
    const CaptureTarget target = CaptureTarget::ofWindow(window.hwnd());
    PointerSettings none;
    none.showCursor = false;
    CHECK(steady("снимок без указателя", [&] { return shots.value()->capture(target, none).ok(); }));
    CHECK(steady("снимок", [&] { return shots.value()->capture(target, PointerSettings{}).ok(); }));
    // Рост, который прекращается, — запас системы, а не утечка.
    CHECK(steady("снимок, долгий ряд", [&] { return shots.value()->capture(target, PointerSettings{}).ok(); }, 40));
}
