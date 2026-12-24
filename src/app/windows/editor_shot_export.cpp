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
    ++attempt_;
    // До refresh(): он выключит кнопки, и фокус достался бы соседней. refresh() вернёт его после экспорта.
    const winrt::Microsoft::UI::Xaml::Controls::Control canvas = surface_->canvas().element();
    const auto held = winrt::Microsoft::UI::Xaml::Input::FocusManager::GetFocusedElement(page_->Root().XamlRoot())
                          .try_as<winrt::Microsoft::UI::Xaml::Controls::Control>();
    if (held && held != canvas) {
        lent_ = held;
        canvas.Focus(winrt::Microsoft::UI::Xaml::FocusState::Programmatic);
    }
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
    // Сохранение, отложенное до ответа на сообщение у панели, зовёт done ещё раз.
    auto done = [weak = weak_from_this(), generation = generation_, copy, revision, attempt = attempt_](bool ok) {
        const auto self = weak.lock();
        if (self && self->generation_ == generation) self->sent(ok, copy, revision, attempt);
    };
    if (copy) {
        app().copyShot(image, std::move(done));
        return;
    }
    app().saveShot(std::move(image), std::move(done));
}

void ShotSession::sent(bool ok, bool copy, std::uint64_t revision, std::uint64_t attempt) {
    if (attempt == attempt_) setBusy(false);  // поздний ответ не снимает блокировку нового экспорта
    if (ok) {
        exported_ = true;
        surface_->model().markExported(revision);
        // Пока шла запись файла, снимок могли изменить или начать новый экспорт: тогда окно остаётся.
        if (!copy && !busy_ && surface_->model().revision() == revision && !entry_->pending() &&
            !surface_->gesture().active()) {
            finish();
            return;
        }
    }
    if (busy_) return;  // подписи расставит ответ нового экспорта
    refresh();
    if (copy) say(ok ? L"Скопировано" : L"Буфер обмена занят. Подробности в сообщении у панели", !ok);
    else if (ok) say(L"Сохранён прежний вариант. Новые правки ещё не сохранены", true);
    else say(L"Снимок не сохранён. Подробности в сообщении у панели", true);
}

void ShotSession::retry() {
    exportError_.reset();
    lent_ = nullptr;
    status_.clear();
    surface_->retry();
}

bool ShotSession::lost() const {
    return open_ && (busy_ || surface_->model().unsaved() || entry_->pending() || (captured_ && !exported_));
}

void ShotSession::requestClose() {
    if (!open_ || cover_.locked()) return;
    if (dialog_) {
        window_->show();
        return;
    }
    entry_->commit();
    surface_->gesture().cancel();
    if (!lost()) {
        finish();
        return;
    }
    window_->show();  // закрытие с панели задач приходит и к свёрнутому окну: вопрос должен быть виден
    dialog_ = confirmDialog(page_->Root(), L"Закрыть без сохранения?",
                            exported_ || !captured_ ? L"Несохранённые правки будут потеряны."
                                                    : L"Снимок есть только в памяти и будет потерян.",
                            L"Закрыть", [weak = weak_from_this(), question = ++question_](bool yes) {
                                const auto self = weak.lock();
                                if (!self || self->question_ != question) return;
                                self->dialog_ = nullptr;
                                if (yes) self->finish();
                            });
}

}  // namespace sk
