// Дескрипторы не должны копиться от записи к записи: программа живёт в трее неделями.
#include "../../src/engine/capture/frame_source.h"
#include "../../src/engine/encode/encoders.h"
#include "../../src/engine/encode/media_reader.h"
#include "../../src/engine/record/support.h"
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

TEST(handles_shots_are_released) {
    TestWindow window(80, 80, 480, 360);
    Harness h;
    auto shots = ShotService::create(h.rec.get());
    REQUIRE(shots.ok());
    CHECK(steady("снимок", [&] {
        (void)shots.value()->capture(CaptureTarget::ofWindow(window.hwnd()), PointerSettings{});
    }));
}
