// Снимки: свой захват и свой композитор, ролик не затрагивается. Всё остаётся в памяти.
#include "shot_service.h"

#include <cstring>
#include <mutex>
#include <new>
#include <optional>
#include <utility>

#include "../platform/clock.h"
#include "../platform/journal.h"
#include "../render/pointer_tracker.h"
#include "shot_context.h"

namespace sk {
namespace {

// «Включать указатель в PNG» выражается самими настройками: при выключенном вызывающий передаёт
// все эффекты мыши выключенными.
bool wantsPointer(const PointerSettings& pointer) { return pointer.showCursor || pointer.halo || pointer.clicks; }

void hidePointer(PointerStyle& style) {
    style.cursor = false;
    style.halo = false;
    style.clicks = false;
    style.hints = false;
}

// Указатель над источником отдельного снимка. Сочетания клавиш видны только в видео.
Scene pointerScene(const CaptureTarget& target, const PointerSettings& pointer, unsigned dpi) {
    Scene scene;
    if (!wantsPointer(pointer)) {
        hidePointer(scene.pointerStyle);
        return scene;
    }
    scene.pointerStyle = pointerStyle(pointer, dpi, false);
    scene.pointerStyle.hints = false;
    if (const auto tracker = PointerTracker::create()) {
        tracker->setTarget(target);
        tracker->setOptions(pointer);
        scene.pointer = tracker->sample(inspectTarget(target).desktop, now());
        scene.pointer.hint.clear();
    }
    return scene;
}

Image cropImage(const Image& source, const RectI& rect) {
    Image out(rect.size());
    for (int y = 0; y < rect.h; ++y) {
        std::memcpy(out.row(y), source.row(rect.y + y) + static_cast<std::size_t>(rect.x) * 4,
                    static_cast<std::size_t>(rect.w) * 4);
    }
    return out;
}

template <class T, class F>
Result<T> guarded(F&& body) {
    Error error{ErrorCode::CaptureFailed};
    try {
        Result<T> result = body();
        if (result) return result;
        error = result.error();
    } catch (const winrt::hresult_error& failure) {
        error = hrError(ErrorCode::CaptureFailed, failure.code());
    } catch (const std::bad_alloc&) {
        error = hrError(ErrorCode::CaptureFailed, E_OUTOFMEMORY);
    } catch (const std::exception&) {
        error = Error{ErrorCode::CaptureFailed};
    }
    journalError("shot.failed", error);
    return error;
}

class ShotServiceImpl final : public ShotService {
public:
    explicit ShotServiceImpl(Recorder* recorder) : recorder_(recorder) {}

    void setContext(ShotContext next) {
        const std::lock_guard lock(contextMutex_);
        context_ = std::move(next);
    }

    Result<PendingShot> currentFrame(const CaptureTarget& target, const PointerSettings& pointer) override {
        const ComScope com;
        const std::lock_guard lock(mutex_);
        return guarded<PendingShot>([&] { return takeCurrent(target, pointer); });
    }

    Result<PendingShot> capture(const CaptureTarget& target, const PointerSettings& pointer) override {
        const ComScope com;
        const std::lock_guard lock(mutex_);
        return guarded<PendingShot>([&] { return takeSource(target, pointer); });
    }

    Result<FrozenMonitor> freeze(const std::wstring& monitorDevice, const PointerSettings& pointer) override {
        const ComScope com;
        const std::lock_guard lock(mutex_);
        return guarded<FrozenMonitor>([&] { return freezeMonitor(monitorDevice, pointer); });
    }

    Result<PendingShot> cropFrozen(const FrozenMonitor& frozen, RectI region) override {
        const ComScope com;
        const std::lock_guard lock(mutex_);
        return guarded<PendingShot>([&] { return cutFrozen(frozen, region); });
    }

    Result<Image> render(const Image& source, const std::vector<InkShape>& ink, const std::vector<Mask>& masks,
                         RectI crop) override {
        const ComScope com;
        const std::lock_guard lock(mutex_);
        return guarded<Image>([&] { return renderEdited(source, ink, masks, crop); });
    }

private:
    Error prepare() {
        if (compositor_ && device_ && !device_->lost()) return {};
        compositor_.reset();
        device_.reset();
        auto device = GraphicsDevice::create();
        if (!device) return device.error();
        auto compositor = Compositor::create(device.value());
        if (!compositor) return compositor.error();
        device_ = std::move(device).value();
        compositor_ = std::move(compositor).value();
        return {};
    }

    SessionState session() const { return recorder_ ? recorder_->status().state : SessionState::Idle; }

    std::optional<ShotContext> context() const {
        const std::lock_guard lock(contextMutex_);
        return context_;
    }

    // Во время сеанса — маски ролика. В ожидании — заданные до старта, а пока о них не сообщали,
    // оставшиеся от прошлого сеанса: лишняя проверка безопаснее пропущенной маски.
    MaskSet activeMasks() const {
        const auto known = context();
        if (session() == SessionState::Idle && known) return known->masks;
        return recorder_ ? recorder_->masks() : MaskSet{};
    }

    // Привязка масок к монитору. None, если её нельзя доказать: тогда решение — «проверить заново».
    VideoOrigin videoFor() const {
        const auto known = context();
        if (!known || known->video.kind == TargetKind::None) return {};
        const TargetState place = inspectTarget(known->video);
        if (place.status != TargetStatus::Ready) return {};
        if (session() != SessionState::Idle) {
            const TargetState live = recorder_->targetState();
            // Сообщённый источник устарел: пишется другое место.
            if (live.status == TargetStatus::Ready && live.desktop != place.desktop) return {};
        }
        return videoOrigin(known->video);  // смену геометрии после проверки масок отвергнет decideShot
    }

    Result<PendingShot> composed(const SourceFrame& frame, const Scene& scene, TargetKind source) {
        auto image = compositor_->composeShot(frame, scene);
        if (!image) return image.error();
        PendingShot shot;
        shot.image = std::move(image).value();
        shot.geometry = frame.geometry;
        shot.source = source;
        return shot;
    }

    // Необработанный исходник без указателя: только для окна проверки.
    Result<PendingShot> review(const SourceFrame& frame, ShotDecision decision, TargetKind source) {
        auto image = compositor_->readSource(frame);
        if (!image) return image.error();
        PendingShot shot;
        shot.image = std::move(image).value();
        shot.geometry = frame.geometry;
        shot.rule = decision.rule;
        shot.masks = std::move(decision.masks);
        shot.source = source;
        return shot;
    }

    Result<PendingShot> takeCurrent(const CaptureTarget& target, const PointerSettings& pointer) {
        const SessionState state = session();
        if (state == SessionState::Recording || state == SessionState::Paused) {
            auto image = recorder_->grabFrame(true, wantsPointer(pointer), false);
            if (!image) return image.error();
            const TargetState video = recorder_->targetState();
            PendingShot shot;
            shot.geometry = {image->size, video.geometry.dpi, video.geometry.rotation};
            shot.image = std::move(image).value();
            shot.source = target.kind;
            return shot;
        }

        if (const Error error = prepare()) return error;
        const auto frame = captureOnce(device_, target);
        if (!frame) return frame.error();
        const auto known = context();
        const bool sameSource = known && known->video == target;
        // Пока о заданном до старта не сообщали, слои на кадр в ожидании накладывает вызывающий через
        // render: маски, оставшиеся в рекордере от прошлого сеанса, к этому кадру не относятся.
        const MaskSet masks = state == SessionState::Idle && !known ? MaskSet{} : activeMasks();
        if (masks.active() && !(sameSource && framePermitted(masks, frame->geometry))) {
            return review(*frame, {ShotRule::ReviewFromScratch, {}}, target.kind);
        }
        Scene scene = pointerScene(target, pointer, frame->geometry.dpi);
        if (sameSource) scene.ink = known->ink;
        if (masks.active()) scene.masks = std::make_shared<const MaskSet>(masks);
        return composed(*frame, scene, target.kind);
    }

    Result<PendingShot> takeSource(const CaptureTarget& target, const PointerSettings& pointer) {
        if (const Error error = prepare()) return error;
        const auto frame = captureOnce(device_, target);
        if (!frame) return frame.error();
        const MaskSet masks = activeMasks();  // после захвата: действуют самые свежие
        if (!masks.active()) {
            return composed(*frame, pointerScene(target, pointer, frame->geometry.dpi), target.kind);
        }
        const ShotOrigin origin = shotOrigin(target, false);
        VideoOrigin video = videoFor();
        // Кадр не того размера, что участок монитора: перенесённые координаты были бы неверны.
        if (origin.kind != ShotOrigin::Kind::Window && frame->geometry.size != origin.onMonitor.size()) video = {};
        return review(*frame, decideShot(masks, video, origin), target.kind);
    }

    Result<FrozenMonitor> freezeMonitor(const std::wstring& device, const PointerSettings& pointer) {
        const auto monitor = findMonitor(device);
        if (!monitor) return Error{ErrorCode::SourceUnavailable};
        if (const Error error = prepare()) return error;
        const CaptureTarget target = CaptureTarget::monitor(device);
        const auto frame = captureOnce(device_, target);
        if (!frame) return frame.error();
        // Указатель запоминается вместе с кадром: пока выбирают область, он уедет.
        Scene at = pointerScene(target, pointer, frame->geometry.dpi);
        auto image = compositor_->readSource(*frame);
        if (!image) return image.error();
        return FrozenMonitor{*monitor, std::move(image).value(), activeMasks(), videoFor(), std::move(at)};
    }

    Result<PendingShot> cutFrozen(const FrozenMonitor& frozen, RectI region) {
        if (frozen.image.empty()) return Error{ErrorCode::InvalidArgument};
        const RectI rect = intersect(region, {0, 0, frozen.image.size.w, frozen.image.size.h});
        if (rect.empty()) return Error{ErrorCode::InvalidArgument};
        PendingShot shot;
        if (frozen.overlay.pointer.inside) {
            // Указатель ложится на весь кадр до обрезки. Маски всегда выше него: при них снимок идёт
            // на проверку, и редактор накладывает их поверх этой картинки.
            if (const Error error = prepare()) return error;
            const GeometryKey whole{frozen.image.size, frozen.monitor.dpi, frozen.monitor.rotation};
            auto drawn = compositor_->composeShot(frozen.image, whole, frozen.overlay);
            if (!drawn) return drawn.error();
            shot.image = cropImage(*drawn, rect);
        } else {
            shot.image = cropImage(frozen.image, rect);
        }
        shot.geometry = {rect.size(), frozen.monitor.dpi, frozen.monitor.rotation};
        shot.source = TargetKind::Region;
        // Действующие сейчас маски важнее, но снятые после стоп-кадра всё равно относятся к нему.
        const MaskSet current = activeMasks();
        const MaskSet& masks = current.active() ? current : frozen.masks;
        if (!masks.active()) return shot;
        ShotOrigin origin;
        origin.kind = ShotOrigin::Kind::Region;
        origin.monitor = monitorKey(frozen.monitor.device);
        origin.onMonitor = rect;
        const bool whole = frozen.image.size == frozen.monitor.bounds.size();
        const VideoOrigin video = current.active() ? videoFor() : frozen.video;
        ShotDecision decision = decideShot(masks, whole ? video : VideoOrigin{}, origin);
        shot.rule = decision.rule;
        shot.masks = std::move(decision.masks);
        return shot;
    }

    Result<Image> renderEdited(const Image& source, const std::vector<InkShape>& ink, const std::vector<Mask>& masks,
                               RectI crop) {
        const auto needed = static_cast<std::size_t>(source.stride()) * static_cast<std::size_t>(source.size.h);
        if (source.size.empty() || source.bgra.size() < needed) return Error{ErrorCode::InvalidArgument};
        const RectI whole{0, 0, source.size.w, source.size.h};
        const RectI cut = crop.empty() ? whole : intersect(crop, whole);  // пустая обрезка — весь снимок
        if (cut.empty()) return Error{ErrorCode::InvalidArgument};
        if (const Error error = prepare()) return error;

        const GeometryKey geometry{source.size, 96, Rotation::Deg0};
        Scene scene;
        hidePointer(scene.pointerStyle);
        scene.ink = std::make_shared<const std::vector<InkShape>>(ink);
        if (!masks.empty()) scene.masks = std::make_shared<const MaskSet>(MaskSet{masks, geometry, 0});
        // Обрезка после наложения: плашки у границы выделения сохраняют свой запас.
        auto image = compositor_->composeShot(source, geometry, scene);
        if (!image || cut == whole) return image;
        return cropImage(*image, cut);
    }

    Recorder* const recorder_;

    std::mutex mutex_;  // композитор принадлежит одной операции
    std::shared_ptr<GraphicsDevice> device_;
    std::unique_ptr<Compositor> compositor_;

    mutable std::mutex contextMutex_;
    std::optional<ShotContext> context_;
};

}  // namespace

Result<std::unique_ptr<ShotService>> ShotService::create(Recorder* recorder) {
    try {
        // Устройство создаётся при первом снимке: сбой графики не должен мешать запуску программы.
        return std::unique_ptr<ShotService>(std::make_unique<ShotServiceImpl>(recorder));
    } catch (const std::bad_alloc&) {
        return hrError(ErrorCode::CaptureFailed, E_OUTOFMEMORY);
    }
}

void setShotContext(ShotService& service, ShotContext context) {
    if (auto* impl = dynamic_cast<ShotServiceImpl*>(&service)) impl->setContext(std::move(context));
}

}  // namespace sk
