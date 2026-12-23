// Запись искусственного окна: настоящий захват, кодировщик и файлы.
#include <algorithm>
#include <cstdlib>

#include "../../src/engine/capture/frame_source.h"
#include "../../src/engine/encode/media_reader.h"
#include "../../src/engine/record/recovery.h"
#include "record_harness.h"

using namespace sk;
using namespace rectest;

namespace {

std::optional<GeometryKey> geometryOf(HWND window) {
    auto device = GraphicsDevice::create();
    if (!device) return std::nullopt;
    const auto frame = captureOnce(device.value(), CaptureTarget::ofWindow(window));
    if (!frame) return std::nullopt;
    return frame->geometry;
}

// Девять точек внутри плашки; отступ убирает влияние цветовой субдискретизации на краях.
bool plateCovers(const Image& image, const RectI& plate) {
    const RectI inner = plate.inflate(-6);
    if (inner.empty() || !RectI{0, 0, image.size.w, image.size.h}.contains(inner)) return false;
    constexpr int kExpected[3] = {static_cast<int>(kPlateColor & 0xFF), static_cast<int>(kPlateColor >> 8 & 0xFF),
                                  static_cast<int>(kPlateColor >> 16 & 0xFF)};
    for (int iy = 0; iy < 3; ++iy) {
        for (int ix = 0; ix < 3; ++ix) {
            const int x = inner.x + ix * (inner.w - 1) / 2;
            const int y = inner.y + iy * (inner.h - 1) / 2;
            const std::uint8_t* pixel = image.row(y) + x * 4;
            for (int c = 0; c < 3; ++c) {
                if (std::abs(static_cast<int>(pixel[c]) - kExpected[c]) > 14) return false;
            }
        }
    }
    return true;
}

}  // namespace

TEST(recorder_window_three_seconds_gives_verified_mp4) {
    const Dirs dirs("rec-basic");
    TestWindow window(80, 80, 640, 480);
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r) || !startRecording(h, r)) return;
    pause(3000ms);
    const auto result = stopAndWait(h);
    if (!result || result->error) return;
    CHECK(result->reason == StopReason::User);
    CHECK_NEAR(seconds(result->duration), 3.0, 0.25);
    CHECK(result->bytes > 0);
    CHECK(result->fragments.empty());
    CHECK(!result->cover.empty());
    const auto info = readMediaInfo(result->file);
    REQUIRE(info.ok());
    CHECK(info->hasVideo);
    CHECK(info->hasAudio);
    CHECK(info->frame == result->frame);
    CHECK_NEAR(seconds(info->duration), 3.0, 0.25);
    CHECK(findUnfinished(dirs.app).empty());
    CHECK_EQ(countFiles(dirs.video), std::size_t{1});
}

TEST(recorder_pause_is_cut_from_video) {
    const Dirs dirs("rec-pause");
    TestWindow window(80, 80, 480, 360);
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r) || !startRecording(h, r)) return;
    pause(1000ms);
    CHECK(h.rec->pause().accepted);
    const Ticks frozen = h.rec->status().duration;
    pause(1500ms);
    CHECK_EQ(h.rec->status().duration, frozen);
    CHECK(h.rec->resume().accepted);
    CHECK(h.waitState(SessionState::Recording));
    pause(1000ms);
    const auto result = stopAndWait(h);
    if (result && !result->error) CHECK_NEAR(seconds(result->duration), 2.0, 0.25);
}

TEST(recorder_stop_while_paused_keeps_first_part) {
    const Dirs dirs("rec-stop-paused");
    TestWindow window(80, 80, 480, 360);
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r) || !startRecording(h, r)) return;
    pause(1000ms);
    CHECK(h.rec->pause().accepted);
    pause(800ms);
    const auto result = stopAndWait(h);
    if (result && !result->error) CHECK_NEAR(seconds(result->duration), 1.0, 0.25);
}

TEST(recorder_double_stop_single_file) {
    const Dirs dirs("rec-double-stop");
    TestWindow window(80, 80, 480, 360);
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r) || !startRecording(h, r)) return;
    pause(700ms);
    CHECK(h.rec->stop().accepted);
    CHECK(!h.rec->stop().accepted);
    const auto result = h.waitResult();
    REQUIRE(result.has_value());
    CHECK(!result->error);
    h.rec->waitFinished();
    CHECK_EQ(h.pendingResults(), std::size_t{0});
    CHECK_EQ(countFiles(dirs.video, ".mp4"), std::size_t{1});
}

TEST(recorder_cancel_before_first_frame_leaves_nothing) {
    const Dirs dirs("rec-cancel");
    TestWindow window(80, 80, 480, 360);
    Harness h;
    RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r)) return;

    r.video.countdown = 3;
    CHECK(h.rec->start(r).accepted);
    CHECK(h.rec->status().state == SessionState::Countdown);
    pause(300ms);
    CHECK(h.rec->cancel().accepted);
    auto error = h.waitAborted();
    REQUIRE(error.has_value());
    CHECK(error->code == ErrorCode::Cancelled);
    CHECK_EQ(countFiles(dirs.video), std::size_t{0});

    r.video.countdown = 0;
    CHECK(h.rec->start(r).accepted);
    CHECK(h.rec->cancel().accepted);
    error = h.waitAborted();
    REQUIRE(error.has_value());
    CHECK(error->code == ErrorCode::Cancelled);
    h.rec->waitFinished();
    CHECK_EQ(countFiles(dirs.video), std::size_t{0});
    CHECK(findUnfinished(dirs.app).empty());
    CHECK_EQ(h.pendingResults(), std::size_t{0});
}

TEST(recorder_plate_covers_every_frame_through_resize) {
    const Dirs dirs("rec-mask");
    TestWindow window(80, 80, 640, 480);
    Harness h;
    RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r)) return;
    const auto before = geometryOf(window.hwnd());
    REQUIRE(before.has_value());
    const Mask mask{1, MaskKind::Plate, {120, 100, 160, 120}};
    r.masks = MaskSet{{mask}, *before, 1};
    if (!startRecording(h, r)) return;
    pause(1200ms);

    window.resize(560, 420);
    REQUIRE(h.waitPause(PauseReason::GeometryChanged));
    const Ticks switched = h.rec->status().duration;
    CHECK(h.rec->resume().reject == RejectReason::MasksNotVerified);

    std::optional<GeometryKey> after;
    CHECK(Harness::until([&] {
        after = geometryOf(window.hwnd());
        return after && after->size != before->size && h.rec->targetState().geometry == *after;
    }));
    REQUIRE(after.has_value());
    h.rec->applyMasks(MaskSet{{mask}, *after, 2});
    CHECK(h.rec->status().resumeBlocker == RejectReason::None);
    CHECK(h.rec->resume().accepted);
    CHECK(h.waitState(SessionState::Recording));
    pause(1000ms);
    const auto result = stopAndWait(h);
    if (!result || result->error) return;

    const OutputLayout layout = computeOutput(before->size, SizeProfile::Fit1080);
    const RectI oldPlate = plateInOutput(mask, before->size, layout.content);
    const RectI newPlate = plateInOutput(mask, after->size, fitInside(after->size, layout.frame));
    const Ticks margin = 100 * kTicksPerMs;
    int oldFrames = 0, newFrames = 0, exposed = 0;
    const Error read = readAllFrames(result->file, [&](const Image& image, Ticks at) {
        bool covered = false;
        if (at < switched - margin) {
            ++oldFrames;
            covered = plateCovers(image, oldPlate);
        } else if (at > switched + margin) {
            ++newFrames;
            covered = plateCovers(image, newPlate);
        } else {
            covered = plateCovers(image, oldPlate) || plateCovers(image, newPlate);
        }
        if (!covered) ++exposed;
        return true;
    });
    CHECK(!read);
    CHECK_EQ(exposed, 0);
    CHECK(oldFrames > 10);
    CHECK(newFrames > 10);
}

// Маски размечены на кадре другого размера: пока их не проверят заново, снимок не выдаётся.
TEST(recorder_rejected_masks_block_shots) {
    const Dirs dirs("rec-mask-stale");
    TestWindow window(80, 80, 480, 360);
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r) || !startRecording(h, r)) return;
    pause(600ms);
    CHECK(h.rec->grabFrame(true, false, false).ok());

    CHECK(h.rec->beginMaskEdit().accepted);
    const GeometryKey current = h.rec->targetState().geometry;
    GeometryKey stale = current;
    stale.size = {current.size.w + 40, current.size.h + 30};
    const Mask mask{1, MaskKind::Plate, {60, 50, 120, 90}};
    h.rec->applyMasks(MaskSet{{mask}, stale, 1});
    CHECK(h.rec->masks().active());  // снимок другого источника тоже уйдёт на проверку
    CHECK(h.rec->status().resumeBlocker == RejectReason::MasksNotVerified);
    const auto blocked = h.rec->grabFrame(true, false, false);
    CHECK(!blocked.ok());
    if (!blocked.ok()) CHECK(blocked.error().code == ErrorCode::MaskGeometryChanged);

    h.rec->applyMasks(MaskSet{{mask}, current, 2});
    CHECK(h.rec->status().resumeBlocker == RejectReason::None);
    const auto covered = h.rec->grabFrame(true, false, false);
    CHECK(covered.ok());
    if (covered.ok()) CHECK(plateCovers(covered.value(), mask.rect));
    CHECK(h.rec->resume().accepted);
    pause(600ms);
    stopAndWait(h);
}

TEST(recorder_minimize_pauses_and_close_saves) {
    const Dirs dirs("rec-minimize");
    TestWindow window(80, 80, 480, 360);
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r) || !startRecording(h, r)) return;
    pause(1000ms);
    window.minimize();
    REQUIRE(h.waitPause(PauseReason::SourceMinimized));
    const Ticks frozen = h.rec->status().duration;
    pause(500ms);
    CHECK_EQ(h.rec->status().duration, frozen);
    CHECK(h.rec->resume().reject == RejectReason::SourceNotReady);
    window.restore();
    CHECK(Harness::until([&] { return h.rec->status().resumeBlocker == RejectReason::None; }));
    CHECK(h.rec->status().state == SessionState::Paused);  // без команды не продолжает
    CHECK(h.rec->resume().accepted);
    pause(800ms);
    window.close();
    const auto result = h.waitResult();
    REQUIRE(result.has_value());
    CHECK(result->reason == StopReason::SourceClosed);
    CHECK(!result->error);
    CHECK(std::filesystem::exists(result->file));
    CHECK(seconds(result->duration) > 1.2);
}

TEST(recorder_grab_frame_keeps_recording) {
    const Dirs dirs("rec-grab");
    TestWindow window(80, 80, 480, 360);
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    CHECK(!h.rec->grabFrame(true, false, false).ok());  // вне сеанса кадра нет
    if (!ready(h, r) || !startRecording(h, r)) return;
    pause(600ms);
    const auto shot = h.rec->grabFrame(true, false, false);
    CHECK(shot.ok());
    if (shot.ok()) CHECK(shot->size == h.rec->targetState().geometry.size);
    CHECK(h.rec->grabFrame(false, false, false).ok());
    CHECK(h.rec->status().state == SessionState::Recording);
    pause(600ms);
    const auto result = stopAndWait(h);
    if (result && !result->error) CHECK(seconds(result->duration) > 1.0);
}

TEST(recorder_five_cycles_do_not_leak_handles) {
    const Dirs dirs("rec-cycles");
    TestWindow window(80, 80, 320, 240);
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r)) return;
    const auto cycle = [&] {
        if (!startRecording(h, r)) return false;
        pause(250ms);
        CHECK(h.rec->pause().accepted);
        pause(100ms);
        CHECK(h.rec->resume().accepted);
        pause(250ms);
        const auto result = stopAndWait(h);
        h.rec->waitFinished();
        return result && !result->error;
    };
    // Первый цикл подгружает библиотеки и драйверы, поэтому счёт начинается после него.
    if (!cycle()) return;
    DWORD before = 0, after = 0;
    REQUIRE(::GetProcessHandleCount(::GetCurrentProcess(), &before));
    for (int i = 0; i < 5; ++i) {
        if (!cycle()) return;
    }
    pause(500ms);
    REQUIRE(::GetProcessHandleCount(::GetCurrentProcess(), &after));
    std::printf("  дескрипторы: %lu -> %lu\n", static_cast<unsigned long>(before), static_cast<unsigned long>(after));
    CHECK(after <= before + 60);
    CHECK_EQ(countFiles(dirs.video, ".mp4"), std::size_t{6});
}
