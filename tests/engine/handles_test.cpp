// Дескрипторы не должны копиться от записи к записи: программа живёт в трее неделями.
#include "../../src/engine/capture/frame_source.h"
#include "../../src/engine/encode/encoders.h"
#include "../../src/engine/encode/media_reader.h"
#include "../../src/engine/record/support.h"
#include "../../src/engine/render/pointer_tracker.h"
#include "../../src/engine/shot/shot_service.h"
#include "handle_count.h"
#include "record_harness.h"

using namespace sk;
using namespace rectest;
using handletest::steady;

TEST(handles_graphics_device_is_released) {
    CHECK(steady("устройство графики", [] { CHECK(GraphicsDevice::create().ok()); }));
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
        (void)captureOnce(device.value(), CaptureTarget::ofWindow(window.hwnd()));
    }));
    CHECK(steady("снимок окна на новом устройстве", [&] {
        auto own = GraphicsDevice::create();
        if (own) (void)captureOnce(own.value(), CaptureTarget::ofWindow(window.hwnd()));
    }));
}

TEST(handles_encoders_are_released) {
    const EncodeProfile profile = record::encodeProfile({480, 360}, VideoSettings{});
    CHECK(steady("кодировщик видео", [&] {
        auto encoder = VideoEncoder::create(profile, EncoderKind::Software);
        if (!encoder) return;
        std::vector<VideoPacket> packets;
        Image frame({480, 360});
        for (int i = 0; i < 5; ++i) (void)encoder.value()->encode(frame, i, i == 0, packets);
        (void)encoder.value()->drain(packets);
    }));
    CHECK(steady("кодировщик звука", [&] {
        auto encoder = AudioEncoder::create(profile.audioBitrate);
        if (!encoder) return;
        std::vector<AudioPacket> packets;
        const std::vector<std::int16_t> silence(static_cast<std::size_t>(48000) * 2);
        (void)encoder.value()->encode(silence.data(), 48000, packets);
        (void)encoder.value()->drain(packets);
    }));
}

TEST(handles_recording_cycles_are_released) {
    const Dirs dirs("handles-record");
    TestWindow window(80, 80, 480, 360);
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r)) return;
    std::filesystem::path last;
    CHECK(steady("запись", [&] {
        if (!startRecording(h, r)) return;
        pause(400ms);
        const auto result = stopAndWait(h);
        if (result) last = result->file;
    }));
    CHECK(steady("чтение готового ролика", [&] { (void)readFrameAt(last, 0); }));
}

// Программа проверяет источник и звук перед каждой записью и ставит её на паузу: это отдельные пути.
TEST(handles_check_and_pause_are_released) {
    const Dirs dirs("handles-check");
    TestWindow window(80, 80, 480, 360);
    Harness h;
    RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r)) return;
    CHECK(steady("проверка перед записью", [&] { (void)h.rec->check(r); }));
    RecordRequest sound = r;
    sound.audio.speaker = true;
    sound.audio.microphone = true;
    CHECK(steady("проверка перед записью со звуком", [&] { (void)h.rec->check(sound); }));
    CHECK(steady("запись со звуком и паузой", [&] {
        if (!startRecording(h, sound)) return;
        pause(300ms);
        CHECK(h.rec->pause().accepted);
        pause(100ms);
        CHECK(h.rec->resume().accepted);
        pause(300ms);
        (void)stopAndWait(h);
        h.rec->waitFinished();
    }));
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
    CHECK(steady("снимок без указателя", [&] { (void)shots.value()->capture(target, none); }));
    CHECK(steady("снимок", [&] { (void)shots.value()->capture(target, PointerSettings{}); }));
    // Рост, который прекращается, — запас системы, а не утечка.
    CHECK(steady("снимок, долгий ряд", [&] { (void)shots.value()->capture(target, PointerSettings{}); }, 40));
}
