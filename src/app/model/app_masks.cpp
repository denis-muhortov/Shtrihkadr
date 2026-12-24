#include "../../engine/platform/shell.h"
#include "app_core.h"
#include "messages.h"

namespace sk {

bool AppCore::masksMatchSource() const {
    if (!masks_.active() || !state_.source) return true;
    // Рамка окна и кадр захвата могут отличаться на пиксели. Окно сверяет сам рекордер, по кадру.
    if (state_.source->target.kind == TargetKind::Window) return true;
    return inspectTarget(state_.source->target).geometry == masks_.verified;
}

void AppCore::finishMasksFirst() {
    // Размеченное, но не применённое ещё не действует: ролик показал бы то, что пользователь закрывает.
    CardContent card;
    card.kind = CardKind::Attention;
    card.tag = "masks";
    card.title = L"Сначала закончите со скрытыми участками";
    card.text = L"Нажмите «Применить» или «Отмена» в окне «Скрыть участок».";
    card.actions.push_back({L"Показать окно", Icon::Shield, [this] { windows_->raiseMaskEditor(); }, true});
    windows_->showCard(std::move(card));
    windows_->raiseMaskEditor();
}

void AppCore::editMasks() {
    if (maskEditing_) {
        windows_->raiseMaskEditor();
        return;
    }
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
        maskEditing_ = true;
        longWork_->post([this, retry] {
            auto frame = recorder_->grabFrame(false, false, false);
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
                maskEditing_ = false;
                recorder_->cancelMaskEdit();
                shotFailed(error, retry);
            });
        });
        return;
    }

    if (!sourceReady(retry)) return;
    const CaptureTarget target = state_.source->target;
    maskEditing_ = true;
    withShots([this, target, retry](ShotService& shots) {
        PointerSettings none;
        none.showCursor = false;
        auto shot = std::make_shared<Result<PendingShot>>(shots.capture(target, none));
        post([this, shot, retry] {
            if (shot->ok()) {
                openMaskEditor(std::move((*shot)->image), (*shot)->geometry);
                return;
            }
            maskEditing_ = false;
            shotFailed(shot->error(), retry);
        });
    }, [this] { maskEditing_ = false; });
}

void AppCore::openMaskEditor(Image frame, GeometryKey geometry) {
    beginService();
    const MaskSet current = active() ? recorder_->masks() : masks_;
    const auto target = state_.source ? state_.source->target : CaptureTarget{};
    windows_->editVideoMasks(std::move(frame), geometry, current, [this, target](std::optional<MaskSet> masks) {
        maskEditing_ = false;
        endService();
        windows_->closeCard("masks");
        // Маски размечены на кадре этого источника: к другому они не относятся.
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
    if (maskEditing_) {
        finishMasksFirst();
        return;
    }
    CardContent card;
    card.kind = CardKind::Attention;
    card.tag = "masks";
    card.title = L"Снять все маски?";
    card.text = L"Скрытые участки станут видны в следующих кадрах. " +
                std::wstring(active() ? L"Запись встанет на паузу для проверки." : L"");
    card.actions.push_back({L"Снять маски", Icon::Trash, [this] { removeMasks(); }, true});
    card.actions.push_back({L"Отмена", Icon::Close, {}});
    card.focus = 1;
    windows_->showCard(std::move(card));
}

void AppCore::removeMasks() {
    if (maskEditing_) {  // вопрос мог остаться на экране с прошлого раза
        finishMasksFirst();
        return;
    }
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

void AppCore::checkFrame(bool open, bool activate) {
    if (!canExecute(Command::CheckFrame)) return;
    frameOpen_ = frameOpen_ || open;
    frameActivate_ = frameActivate_ || activate;
    if (std::exchange(frameBusy_, true)) return;
    longWork_->post([this] {
        auto frame = recorder_->grabFrame(true, true, true);
        const Error error = frame.error();
        auto image = std::make_shared<Image>(frame.ok() ? std::move(*frame) : Image{});
        post([this, image, error] {
            frameBusy_ = false;
            const bool wanted = std::exchange(frameOpen_, false) || windows_->frameCheckOpen();
            const bool front = std::exchange(frameActivate_, false);
            // Окно могли закрыть, а запись остановить, пока снимался кадр.
            if (!wanted || !canExecute(Command::CheckFrame)) return;
            windows_->showFrameCheck(std::move(*image), error ? errorText(error) + L"." : std::wstring(), front);
        });
    });
}

void AppCore::refreshFrameCheck() {
    if (windows_->frameCheckOpen()) checkFrame(false, false);
}

void AppCore::offerFrameCheck() {
    // Окно развернули или Windows разблокировали: показать, что увидит зритель, и ждать «Продолжить».
    const RecorderStatus& r = state_.recorder;
    const bool paused = r.state == SessionState::Paused;
    const bool blocked = paused && (r.resumeBlocker == RejectReason::SourceNotReady ||
                                    r.resumeBlocker == RejectReason::Locked);
    const bool returned = std::exchange(sourceBlocked_, blocked) && paused && r.resumeBlocker == RejectReason::None;
    if (returned) checkFrame(true, false);
}

void AppCore::setDrawing(bool on) {
    drawingBeforeShot_ = false;  // явное решение важнее возврата после редактора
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
    const bool service = serviceDepth_ > 0;  // холст поверх выделения или редактора забрал бы мышь: включит endService
    if (service) drawingHeld_ = on;
    ink_->setActive(on && !service);
    if (recorder_) recorder_->setPointerSuppressed(on || service);
    windows_->showPalette(on && !service);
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
