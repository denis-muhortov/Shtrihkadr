#include "pch.h"
#include "editor_shot.h"

#include "../model/app_controller.h"

namespace sk {

bool ShotSession::allowed() const {
    return surface_->loaded() && !surface_->renderError() && !exportError_ && gate_.allows(surface_->model().masks());
}

std::wstring ShotSession::blockedReason() const {
    if (surface_->renderError() || exportError_) return L"Сначала проверьте ещё раз";
    if (gate_.rule() == ShotRule::ReviewFromScratch)
        return L"Сначала поставьте плашку и отметьте «Проверено» или «Скрывать нечего»";
    return L"Сначала отметьте «Проверено»";
}

void ShotSession::setBusy(bool on) {
    busy_ = on;
    surface_->setLocked(on);
}

void ShotSession::exportShot(bool copy) {
    if (!open_ || busy_ || dialog_) return;
    entry_->commit();
    EditorGesture& gesture = surface_->gesture();
    gesture.cancel();
    surface_->update();
    if (surface_->tool() == EditorTool::Crop && gesture.cropPending()) {
        say(L"Сначала примените обрезку или отмените её клавишей Esc", true);
        return;
    }
    if (!allowed()) {
        say(blockedReason(), true);
        return;
    }
    setBusy(true);
    say(copy ? L"Копируем…" : L"Сохраняем…");
    refresh();
    const EditorModel& model = surface_->model();
    renderInBackground(surface_->request(model.crop().value_or(RectI{})),
                       [weak = weak_from_this(), generation = generation_, copy,
                        revision = model.revision()](RenderOutcome outcome) {
                           const auto self = weak.lock();
                           if (!self || self->generation_ != generation) return;
                           if (outcome.image) {
                               self->send(std::move(*outcome.image), copy, revision);
                               return;
                           }
                           // Без наложенных слоёв ничего не выдаётся: ни в файл, ни в буфер.
                           self->exportError_ = outcome.error;
                           self->setBusy(false);
                           self->status_.clear();
                           self->refresh();
                       });
}

void ShotSession::send(Image image, bool copy, std::uint64_t revision) {
    auto done = [weak = weak_from_this(), generation = generation_, copy, revision](bool ok) {
        const auto self = weak.lock();
        if (self && self->generation_ == generation) self->sent(ok, copy, revision);
    };
    if (copy) {
        app().copyShot(image, std::move(done));
        return;
    }
    app().saveShot(std::move(image), std::move(done));
}

void ShotSession::sent(bool ok, bool copy, std::uint64_t revision) {
    setBusy(false);
    if (ok) {
        exported_ = true;
        surface_->model().markExported(revision);
        // Пока шла запись файла, снимок могли изменить: тогда окно остаётся.
        if (!copy && surface_->model().revision() == revision) {
            finish();
            return;
        }
    }
    refresh();
    if (copy) say(ok ? L"Скопировано" : L"Буфер обмена занят. Подробности в сообщении у панели", !ok);
    else if (ok) say(L"Сохранён прежний вариант. Новые правки ещё не сохранены", true);
    else say(L"Снимок не сохранён. Подробности в сообщении у панели", true);
}

void ShotSession::retry() {
    exportError_.reset();
    status_.clear();
    surface_->retry();
}

void ShotSession::requestClose() {
    if (!open_ || dialog_) return;
    entry_->commit();
    surface_->gesture().cancel();
    const bool lost = surface_->model().unsaved() || (captured_ && !exported_);
    if (!lost) {
        finish();
        return;
    }
    dialog_ = confirmDialog(page_->Root(), L"Закрыть без сохранения?",
                            exported_ || !captured_ ? L"Несохранённые правки будут потеряны."
                                                    : L"Снимок есть только в памяти и будет потерян.",
                            L"Закрыть", [weak = weak_from_this(), generation = generation_](bool yes) {
                                const auto self = weak.lock();
                                if (!self || self->generation_ != generation) return;
                                self->dialog_ = nullptr;
                                if (yes) self->finish();
                            });
}

}  // namespace sk
