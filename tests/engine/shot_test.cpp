// Снимки: экспорт без масок, стоп-кадр, разметка редактора и правила проверки при действующих масках.
#include "../../src/engine/shot/shot_context.h"
#include "capture_checks.h"

using namespace sk;
using namespace capcheck;

namespace {

constexpr std::uint32_t kPlate = kPlateColor & 0xFFFFFF;

PointerSettings noPointer() {
    PointerSettings settings;
    settings.showCursor = false;
    return settings;
}

// Рекордер с заданным состоянием: проверяются решения снимка, а не запись.
class FakeRecorder final : public Recorder {
public:
    SessionState session = SessionState::Idle;
    MaskSet set;
    TargetState live;
    Image frame;
    Error grabError;
    std::optional<bool> askedPointer;

    Readiness check(const RecordRequest&) override { return {}; }
    Transition start(RecordRequest) override { return {}; }
    Transition skipCountdown() override { return {}; }
    Transition cancel() override { return {}; }
    Transition pause() override { return {}; }
    Transition resume() override { return {}; }
    Transition stop(StopReason) override { return {}; }
    void waitFinished() override {}
    void setSpeaker(bool) override {}
    void setMicrophone(bool) override {}
    void setGain(float, float) override {}
    void setInputDevice(const std::string&) override {}
    void setOutputDevice(const std::string&) override {}
    void setInk(std::shared_ptr<const std::vector<InkShape>>) override {}
    void setPointer(const PointerSettings&, bool) override {}
    void setPointerSuppressed(bool) override {}
    Transition beginMaskEdit() override { return {}; }
    void applyMasks(const MaskSet& next) override { set = next; }
    void cancelMaskEdit() override {}
    MaskSet masks() const override { return set; }
    Result<Image> grabFrame(bool, bool includePointer) override {
        askedPointer = includePointer;
        if (grabError) return grabError;
        return frame;
    }
    TargetState targetState() const override { return live; }
    void onSessionLocked(bool) override {}
    void onSuspend(bool) override {}
    RecorderStatus status() const override {
        RecorderStatus result;
        result.state = session;
        return result;
    }
};

Image plain(SizeI size, std::uint32_t rgb) {
    Image image(size);
    for (std::size_t i = 0; i < image.bgra.size(); i += 4) {
        image.bgra[i] = static_cast<std::uint8_t>(rgb & 0xFF);
        image.bgra[i + 1] = static_cast<std::uint8_t>((rgb >> 8) & 0xFF);
        image.bgra[i + 2] = static_cast<std::uint8_t>((rgb >> 16) & 0xFF);
        image.bgra[i + 3] = 0xFF;
    }
    return image;
}

std::unique_ptr<ShotService> service(Recorder* recorder) {
    auto created = ShotService::create(recorder);
    CHECK(created.ok());
    return created.ok() ? std::move(created).value() : nullptr;
}

}  // namespace

TEST(shot_window_without_masks_is_ready_for_export) {
    if (!captureDevice()) return;
    TestWindow window(80, 80, 320, 240);
    REQUIRE(window.ready());
    const auto shots = service(nullptr);
    REQUIRE(shots != nullptr);
    PendingShot shot;
    until([&] {
        auto taken = shots->capture(CaptureTarget::ofWindow(window.hwnd()), noPointer());
        if (!taken) return false;
        shot = std::move(taken).value();
        return wrongCells(shot.image, window) == 0;
    });
    CHECK(shot.rule == ShotRule::ExportNow);
    CHECK(shot.source == TargetKind::Window);
    CHECK(shot.masks.empty());
    CHECK(shot.image.size == (SizeI{320, 240}));
    CHECK(shot.geometry.size == shot.image.size);
    CHECK_EQ(wrongCells(shot.image, window), 0);
}

TEST(shot_frozen_monitor_crop_is_pixel_exact) {
    if (!captureDevice()) return;
    TestWindow window(80, 80, 320, 240);
    REQUIRE(window.ready());
    const auto monitor = monitorOf(window.hwnd());
    REQUIRE(monitor.has_value());
    const PointI origin = placeOn(window, *monitor);
    const auto shots = service(nullptr);
    REQUIRE(shots != nullptr);
    FrozenMonitor frozen;
    until([&] {
        auto taken = shots->freeze(monitor->device);
        if (!taken) return false;
        frozen = std::move(taken).value();
        return wrongCells(frozen.image, window, origin) == 0;
    });
    REQUIRE(frozen.image.size == monitor->bounds.size());

    const RectI cell = window.cellRect(1, 1).offset(origin.x, origin.y);
    const auto cut = shots->cropFrozen(frozen, cell);
    REQUIRE(cut.ok());
    CHECK(cut->rule == ShotRule::ExportNow);
    CHECK(cut->source == TargetKind::Region);
    REQUIRE(cut->image.size == cell.size());
    const std::uint32_t color = TestWindow::cellColor(1, 1);
    CHECK(pixelIs(cut->image, 0, 0, color));
    CHECK(pixelIs(cut->image, cell.w - 1, cell.h - 1, color));

    CHECK(shots->cropFrozen(frozen, {}).error().code == ErrorCode::InvalidArgument);
    const auto clipped = shots->cropFrozen(frozen, {-20, -20, 50, 40});
    REQUIRE(clipped.ok());
    CHECK(clipped->image.size == (SizeI{30, 20}));
}

TEST(shot_render_applies_ink_masks_and_crop) {
    if (!GraphicsDevice::create()) {
        std::printf("  ПРОПУСК: нет Direct3D 11\n");
        return;
    }
    const auto shots = service(nullptr);
    REQUIRE(shots != nullptr);
    const Image source = plain({200, 120}, 0x606060);
    InkShape box;
    box.id = 1;
    box.tool = InkTool::Rectangle;
    box.style.color = 0xFFFF0000;
    box.style.width = 6;
    box.points = {{120, 30}, {180, 90}};
    const std::vector<Mask> masks{{1, MaskKind::Plate, {20, 20, 40, 30}}};

    const auto image = shots->render(source, {box}, masks, {10, 10, 180, 100});
    REQUIRE(image.ok());
    REQUIRE(image->size == (SizeI{180, 100}));
    CHECK(pixelIs(*image, 30, 25, kPlate, 1));    // середина плашки
    CHECK(pixelIs(*image, 8, 10, kPlate, 1));     // запас плашки: (18, 20) исходника
    CHECK(pixelIs(*image, 3, 3, 0x606060, 1));    // вне плашки
    CHECK(pixelIs(*image, 140, 20, 0xFF0000, 8));  // верхняя сторона рамки: (150, 30)

    const auto whole = shots->render(source, {}, {}, {});
    REQUIRE(whole.ok());
    CHECK(whole->size == source.size);
    CHECK(shots->render(source, {}, {}, {500, 500, 10, 10}).error().code == ErrorCode::InvalidArgument);
    CHECK(shots->render(Image{}, {}, {}, {}).error().code == ErrorCode::InvalidArgument);
}

TEST(shot_current_frame_takes_recorder_frame_while_recording) {
    FakeRecorder recorder;
    recorder.session = SessionState::Recording;
    recorder.frame = plain({64, 48}, 0x123456);
    recorder.live.status = TargetStatus::Ready;
    recorder.live.geometry = {{64, 48}, 144, Rotation::Deg0};
    const auto shots = service(&recorder);
    REQUIRE(shots != nullptr);
    CaptureTarget target;
    target.kind = TargetKind::Window;

    const auto shot = shots->currentFrame(target, noPointer());
    REQUIRE(shot.ok());
    CHECK(shot->rule == ShotRule::ExportNow);
    CHECK(shot->image.bgra == recorder.frame.bgra);
    CHECK(shot->geometry == recorder.live.geometry);
    CHECK(recorder.askedPointer == false);

    CHECK(shots->currentFrame(target, PointerSettings{}).ok());
    CHECK(recorder.askedPointer == true);

    // Непроверенная геометрия масок: кадр не выдаётся вовсе.
    recorder.grabError = Error{ErrorCode::MaskGeometryChanged};
    CHECK(shots->currentFrame(target, noPointer()).error().code == ErrorCode::MaskGeometryChanged);
}

TEST(shot_with_video_masks_requires_review) {
    if (!captureDevice()) return;
    TestWindow window(80, 80, 320, 240);
    REQUIRE(window.ready());
    const auto monitor = monitorOf(window.hwnd());
    REQUIRE(monitor.has_value());
    const PointI origin = placeOn(window, *monitor);
    const auto video = CaptureTarget::monitor(monitor->device);
    const RectI secret = window.cellRect(0, 0).offset(origin.x, origin.y);

    FakeRecorder recorder;
    recorder.session = SessionState::Recording;
    recorder.live = inspectTarget(video);
    recorder.set = MaskSet{{{7, MaskKind::Plate, secret}}, recorder.live.geometry, 1};
    const auto shots = service(&recorder);
    REQUIRE(shots != nullptr);

    // Источник ролика неизвестен: привязка не доказана. Исходник отдаётся нетронутым для проверки.
    PendingShot shot;
    until([&] {
        auto taken = shots->capture(video, PointerSettings{});
        if (!taken) return false;
        shot = std::move(taken).value();
        return wrongCells(shot.image, window, origin) == 0;
    });
    CHECK(shot.rule == ShotRule::ReviewFromScratch);
    CHECK(shot.masks.empty());
    CHECK_EQ(wrongCells(shot.image, window, origin), 0);

    setShotContext(*shots, {video, {}, nullptr});
    const RectI part{origin.x, origin.y, 320, 240};
    const auto region = shots->capture(CaptureTarget::regionOn(monitor->device, part), noPointer());
    REQUIRE(region.ok());
    CHECK(region->rule == ShotRule::ReviewWithMasks);
    REQUIRE(region->masks.size() == 1);
    CHECK(region->masks[0].rect == window.cellRect(0, 0));

    const auto other = shots->capture(CaptureTarget::ofWindow(window.hwnd()), noPointer());
    REQUIRE(other.ok());
    CHECK(other->rule == ShotRule::ReviewFromScratch);

    // Ролик пишет окно: снимок экрана всегда проверяется заново.
    setShotContext(*shots, {CaptureTarget::ofWindow(window.hwnd()), {}, nullptr});
    const auto screen = shots->capture(video, noPointer());
    REQUIRE(screen.ok());
    CHECK(screen->rule == ShotRule::ReviewFromScratch);
}

TEST(shot_frozen_monitor_keeps_masks_of_its_moment) {
    if (!captureDevice()) return;
    TestWindow window(80, 80, 320, 240);
    REQUIRE(window.ready());
    const auto monitor = monitorOf(window.hwnd());
    REQUIRE(monitor.has_value());
    const PointI origin = placeOn(window, *monitor);
    const auto video = CaptureTarget::monitor(monitor->device);

    FakeRecorder recorder;
    recorder.session = SessionState::Recording;
    recorder.live = inspectTarget(video);
    recorder.set = MaskSet{{{7, MaskKind::Plate, window.cellRect(0, 0).offset(origin.x, origin.y)}},
                           recorder.live.geometry, 1};
    const auto shots = service(&recorder);
    REQUIRE(shots != nullptr);
    setShotContext(*shots, {video, {}, nullptr});
    const auto frozen = shots->freeze(monitor->device);
    REQUIRE(frozen.ok());

    // Запись закончилась и маски сняты, пока пользователь выбирал область.
    recorder.session = SessionState::Idle;
    recorder.set = {};
    setShotContext(*shots, {video, {}, nullptr});
    const auto shot = shots->cropFrozen(frozen.value(), {origin.x, origin.y, 320, 240});
    REQUIRE(shot.ok());
    CHECK(shot->rule == ShotRule::ReviewWithMasks);
    REQUIRE(shot->masks.size() == 1);
    CHECK(shot->masks[0].rect == window.cellRect(0, 0));
}

TEST(shot_current_frame_in_idle_applies_preset_masks) {
    const auto device = captureDevice();
    if (!device) return;
    TestWindow window(80, 80, 320, 240);
    REQUIRE(window.ready());
    const auto target = CaptureTarget::ofWindow(window.hwnd());
    const auto first = captureOnce(device, target);
    REQUIRE(first.ok());
    const RectI secret = window.cellRect(0, 0);
    const MaskSet masks{{{1, MaskKind::Plate, secret}}, first->geometry, 1};
    const auto shots = service(nullptr);
    REQUIRE(shots != nullptr);
    setShotContext(*shots, {target, masks, nullptr});

    const PointI covered = window.cellCenter(0, 0);
    const PointI open = window.cellCenter(2, 1);
    PendingShot shot;
    until([&] {
        auto taken = shots->currentFrame(target, noPointer());
        if (!taken) return false;
        shot = std::move(taken).value();
        return pixelIs(shot.image, open.x, open.y, TestWindow::cellColor(2, 1));
    });
    CHECK(shot.rule == ShotRule::ExportNow);
    CHECK(pixelIs(shot.image, covered.x, covered.y, kPlate, 1));
    CHECK(pixelIs(shot.image, open.x, open.y, TestWindow::cellColor(2, 1)));

    window.resize(400, 300);
    const auto changed = shots->currentFrame(target, noPointer());
    REQUIRE(changed.ok());
    CHECK(changed->rule == ShotRule::ReviewFromScratch);
}
