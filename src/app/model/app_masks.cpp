#include "../../engine/platform/shell.h"
#include "app_core.h"
#include "messages.h"

namespace sk {

bool AppCore::masksMatchSource() const {
    if (!masks_.active() || !state_.source) return true;
    return inspectTarget(state_.source->target).geometry == masks_.verified;
}

void AppCore::editMasks() {
    if (!state_.source) {
        execute(Command::ChooseSource);
        return;
    }
    if (!canExecute(Command::EditMasks)) return;
    const Action retry = [this] { editMasks(); };

    if (active()) {
        // До подтверждения действуют прежние маски, а запись стоит на «Паузе для проверки».
        const Transition t = recorder_->beginMaskEdit();
        if (!t.accepted && state_.recorder.state != SessionState::Paused) return;
        longWork_->post([this, retry] {
            auto frame = recorder_->grabFrame(false, false);
            const GeometryKey geometry = recorder_->targetState().geometry;
            // Кадр и геометрия обязаны относиться к одному моменту, иначе плашки лягут не туда.
            const bool same = frame.ok() && frame->size == geometry.size;
            auto image = std::make_shared<Image>(frame.ok() ? std::move(*frame) : Image{});
            const Error error = frame.error() ? frame.error() : Error{ErrorCode::MaskGeometryChanged};
            post([this, retry, image, geometry, same, error] {
                if (same) {
                    openMaskEditor(std::move(*image), geometry);
                    return;
                }
                recorder_->cancelMaskEdit();
                shotFailed(error, retry);
            });
        });
        return;
    }

    if (!sourceReady(retry)) return;
    const CaptureTarget target = state_.source->target;
    withShots([this, target, retry](ShotService& shots) {
        PointerSettings none;
        none.showCursor = false;
        auto shot = std::make_shared<Result<PendingShot>>(shots.capture(target, none));
        post([this, shot, retry] {
            if (!shot->ok()) shotFailed(shot->error(), retry);
            else openMaskEditor(std::move((*shot)->image), (*shot)->geometry);
        });
    });
}

void AppCore::openMaskEditor(Image frame, GeometryKey geometry) {
    beginService();
    const MaskSet current = active() ? recorder_->masks() : masks_;
    // Повторный вызов завершает прежнее окно отменой: она не должна снять запрет, поставленный новым.
    const unsigned request = ++maskRequest_;
    const auto target = state_.source ? state_.source->target : CaptureTarget{};
    windows_->editVideoMasks(std::move(frame), geometry, current,
                             [this, request, target](std::optional<MaskSet> masks) {
        endService();
        if (request != maskRequest_) return;
        // Маски размечены на кадре прежнего источника: к новому они не относятся.
        const bool sameSource = state_.source && state_.source->target == target;
        if (masks && sameSource) applyMasks(*masks);
        else if (active()) recorder_->cancelMaskEdit();
    });
}

void AppCore::applyMasks(const MaskSet& masks) {
    masks_ = masks;
    syncShotContext();
    if (active()) recorder_->applyMasks(masks);
    refreshMode();
    notify(AppChange::Masks | AppChange::Mode);
    if (active() && state_.recorder.resumeBlocker == RejectReason::MasksNotVerified) {
        CardContent card;
        card.kind = CardKind::Attention;
        card.tag = "masks";
        card.title = L"Источник снова изменился";
        card.text = L"Проверьте скрытые участки ещё раз.";
        card.actions.push_back({L"Проверить маски", Icon::Shield, [this] { editMasks(); }, true});
        card.actions.push_back({L"Завершить запись", Icon::Stop, [this] { execute(Command::StopRecording); }});
        windows_->showCard(std::move(card));
        return;
    }
    windows_->closeCard("masks");
}

void AppCore::confirmRemoveMasks() {
    if (!canExecute(Command::RemoveMasks)) return;
    CardContent card;
    card.kind = CardKind::Attention;
    card.tag = "masks";
    card.title = L"Снять все маски?";
    card.text = L"Скрытые участки станут видны в следующих кадрах. " +
                std::wstring(active() ? L"Запись встанет на паузу для проверки." : L"");
    card.actions.push_back({L"Снять маски", Icon::Trash, [this] { removeMasks(); }, true});
    card.actions.push_back({L"Отмена", Icon::Close, {}});
    windows_->showCard(std::move(card));
}

void AppCore::removeMasks() {
    MaskSet empty;
    empty.revision = (active() ? recorder_->masks() : masks_).revision + 1;
    if (active()) {
        recorder_->beginMaskEdit();
        empty.verified = recorder_->targetState().geometry;
    } else if (state_.source) {
        empty.verified = inspectTarget(state_.source->target).geometry;
    }
    applyMasks(empty);
}

void AppCore::setDrawing(bool on) {
    if (on == state_.drawing) return;
    if (on) {
        if (!state_.source) {
            execute(Command::ChooseSource);
            return;
        }
        if (!canExecute(Command::ToggleDrawing)) return;
        if (!sourceReady([this] { setDrawing(true); })) return;
    }
    state_.drawing = on;
    ink_->setActive(on);
    if (recorder_) recorder_->setPointerSuppressed(on || serviceDepth_ > 0);
    windows_->showPalette(on);
    notify(AppChange::Drawing);
}

void AppCore::beginService() {
    if (serviceDepth_++ > 0) return;
    drawingHeld_ = state_.drawing;
    if (drawingHeld_) {
        ink_->setActive(false);
        windows_->showPalette(false);
    }
    if (recorder_) recorder_->setPointerSuppressed(true);
}

void AppCore::endService() {
    if (serviceDepth_ == 0 || --serviceDepth_ > 0) return;
    if (std::exchange(drawingHeld_, false) && state_.drawing) {
        ink_->setActive(true);
        windows_->showPalette(true);
    }
    if (recorder_) recorder_->setPointerSuppressed(state_.drawing);
}

}  // namespace sk
