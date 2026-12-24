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

void ShotSession::exportShot(bool copy) {
    if (!open_ || busy() || dialog_) return;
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
    const EditorModel& model = surface_->model();
    const ShotExport::Reply reply{copy, false, exports_.begin(), model.revision()};
    surface_->setLocked(true);
    // До refresh(): он выключит кнопки, и фокус достался бы соседней. refresh() вернёт его после экспорта.
    const winrt::Microsoft::UI::Xaml::Controls::Control canvas = surface_->canvas().element();
    const auto held = winrt::Microsoft::UI::Xaml::Input::FocusManager::GetFocusedElement(page_->Root().XamlRoot())
                          .try_as<winrt::Microsoft::UI::Xaml::Controls::Control>();
    if (held && held != canvas) {
        lent_ = held;
        lentState_ = held.FocusState();
        canvas.Focus(winrt::Microsoft::UI::Xaml::FocusState::Programmatic);
    }
    say(copy ? L"Копируем…" : L"Сохраняем…");
    refresh();
    renderInBackground(surface_->request(model.crop().value_or(RectI{})),
                       [weak = weak_from_this(), generation = generation_, reply](RenderOutcome outcome) {
                           const auto self = weak.lock();
                           if (!self || self->generation_ != generation) return;
                           if (outcome.image) {
                               self->send(std::move(*outcome.image), reply);
                               return;
                           }
                           // Без наложенных слоёв ничего не выдаётся: ни в файл, ни в буфер.
                           self->exportError_ = outcome.error;
                           self->exports_.abort();
                           self->surface_->setLocked(false);
                           self->status_.clear();
                           self->refresh();
                       });
}

void ShotSession::send(Image image, ShotExport::Reply reply) {
    // Сохранение, отложенное до ответа на сообщение у панели, зовёт done ещё раз.
    auto done = [weak = weak_from_this(), generation = generation_, reply](bool ok) mutable {
        const auto self = weak.lock();
        reply.ok = ok;
        if (self && self->generation_ == generation) self->sent(reply);
    };
    if (reply.copy) {
        app().copyShot(image, std::move(done));
        return;
    }
    app().saveShot(std::move(image), std::move(done));
}

// Окно закрывает только пользователь: сохранённый снимок можно доразметить, скопировать или сохранить ещё раз.
void ShotSession::sent(const ShotExport::Reply& reply) {
    const bool editing = entry_->pending() || surface_->gesture().active();
    const ExportNote note = exports_.answer(reply, surface_->model().revision(), editing);
    if (busy()) return;  // подписи расставит ответ нового экспорта
    surface_->setLocked(false);
    refresh();
    switch (note) {
    case ExportNote::None: break;
    case ExportNote::Saved: say(L"Снимок сохранён. Окно можно закрыть"); break;
    case ExportNote::SavedOlder: say(L"Сохранён прежний вариант. Новые правки ещё не сохранены", true); break;
    case ExportNote::SaveFailed: say(L"Снимок не сохранён. Подробности в сообщении у панели", true); break;
    case ExportNote::Copied: say(L"Снимок скопирован"); break;
    case ExportNote::CopiedOlder: say(L"Скопирован прежний вариант. Новых правок в буфере нет", true); break;
    case ExportNote::CopyFailed: say(L"Буфер обмена занят. Подробности в сообщении у панели", true); break;
    }
}

void ShotSession::retry() {
    exportError_.reset();
    lent_ = nullptr;
    status_.clear();
    surface_->retry();
}

bool ShotSession::lost() const {
    return open_ && (busy() || exports_.unsaved(surface_->model().revision()) || entry_->pending() ||
                     (captured_ && !exports_.done()));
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
                            exports_.done() || !captured_ ? L"Несохранённые правки будут потеряны."
                                                    : L"Снимок есть только в памяти и будет потерян.",
                            L"Закрыть", [weak = weak_from_this(), question = ++question_](bool yes) {
                                const auto self = weak.lock();
                                if (!self || self->question_ != question) return;
                                self->dialog_ = nullptr;
                                if (yes) self->finish();
                            });
}

}  // namespace sk
