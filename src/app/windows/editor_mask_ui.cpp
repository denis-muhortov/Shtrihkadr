#include "pch.h"
#include "editor_mask.h"

namespace sk {
namespace {

namespace mux = winrt::Microsoft::UI::Xaml;
namespace muxi = winrt::Microsoft::UI::Xaml::Input;
using winrt::hstring;
using winrt::Windows::System::VirtualKey;

bool down(int key) { return (GetKeyState(key) & 0x8000) != 0; }

void reveal(mux::UIElement const& element, bool on) {
    element.Visibility(on ? mux::Visibility::Visible : mux::Visibility::Collapsed);
}

}  // namespace

void MaskSession::wireChrome() {
    const auto weak = weak_from_this();
    const auto with = [weak](auto action) {
        return [weak, action](auto&&, auto&&) {
            const auto self = weak.lock();
            if (self && self->done_) action(*self);
        };
    };
    const auto label = [](mux::Controls::ContentControl const& control, Icon icon, const wchar_t* title,
                          const std::wstring& name, std::wstring_view keys = {}) {
        control.Content(ui::iconLabel(icon, title, 18));
        ui::describeElement(control.as<mux::Controls::Control>(), name, keys);
    };
    const std::wstring warning = std::wstring(L". ") + kMaskWarning;
    label(page_->Plate(), Icon::Mask, L"Плашка", L"Непрозрачная плашка");
    label(page_->Blur(), Icon::Blur, L"Размытие", L"Размытие" + warning);
    label(page_->Pixelate(), Icon::Pixelate, L"Мозаика", L"Мозаика" + warning);
    label(page_->Add(), Icon::Plus, L"Добавить", L"Добавить участок");
    label(page_->Remove(), Icon::Trash, L"Удалить", L"Удалить выбранный участок", L"Delete");
    label(page_->RemoveAll(), Icon::Clear, L"Снять все", L"Снять все маски");
    label(page_->Cancel(), Icon::Close, L"Отмена", L"Отмена. Прежние маски остаются");
    label(page_->Apply(), Icon::Check, L"Применить", L"Применить");
    label(page_->Retry(), Icon::Refresh, L"Проверить ещё раз", L"Проверить ещё раз");
    ui::describeElement(page_->ZoomIn(), L"Увеличить. Ctrl и колесо мыши");
    ui::describeElement(page_->ZoomOut(), L"Уменьшить. Ctrl и колесо мыши");
    ui::describeElement(page_->ZoomFit(), L"Вписать в окно");

    page_->Plate().Click(with([](MaskSession& self) { self.pickKind(MaskKind::Plate); }));
    page_->Blur().Click(with([](MaskSession& self) { self.pickKind(MaskKind::Blur); }));
    page_->Pixelate().Click(with([](MaskSession& self) { self.pickKind(MaskKind::Pixelate); }));
    page_->Add().Click(with([](MaskSession& self) { self.add(); }));
    page_->Remove().Click(with([](MaskSession& self) { self.removeSelected(); }));
    page_->RemoveAll().Click(with([](MaskSession& self) { self.confirmRemoveAll(); }));
    page_->Cancel().Click(with([](MaskSession& self) { self.cancel(); }));
    page_->Apply().Click(with([](MaskSession& self) { self.apply(); }));
    page_->Retry().Click(with([](MaskSession& self) { self.surface_->retry(); }));
    page_->ShowSource().Click(with([](MaskSession& self) {
        const auto value = self.page_->ShowSource().IsChecked();
        self.surface_->setShowSource(value && value.Value());
    }));
    page_->ZoomIn().Click(with([](MaskSession& self) { self.surface_->canvas().zoomIn(); }));
    page_->ZoomOut().Click(with([](MaskSession& self) { self.surface_->canvas().zoomOut(); }));
    page_->ZoomFit().Click(with([](MaskSession& self) { self.surface_->canvas().fit(); }));

    surface_->events.changed = [weak] { if (const auto self = weak.lock()) self->refresh(); };
    surface_->events.viewChanged = [weak] {
        if (const auto self = weak.lock())
            self->page_->ZoomFit().Content(winrt::box_value(hstring{self->surface_->canvas().zoomText()}));
    };
    page_->Root().PreviewKeyDown([weak](auto&&, muxi::KeyRoutedEventArgs const& args) {
        const auto self = weak.lock();
        if (!self || !self->done_ || self->dialog_) return;  // у открытого вопроса свои клавиши
        if (self->key(args.Key())) args.Handled(true);
    });
}

bool MaskSession::key(VirtualKey code) {
    if (!surface_->loaded()) return false;
    if (code == VirtualKey::Delete) {
        removeSelected();
        return true;
    }
    if (code == VirtualKey::Escape) {
        escape();
        return true;
    }
    const bool onCanvas = surface_->canvas().element().FocusState() != mux::FocusState::Unfocused;
    if (!onCanvas && !list_->hasFocus()) return false;
    if (code == VirtualKey::PageUp || code == VirtualKey::PageDown) {
        cycleMask(code == VirtualKey::PageUp ? -1 : 1);
        return true;
    }
    const int step = down(VK_SHIFT) ? 10 : 1;
    int dx = 0, dy = 0;
    if (code == VirtualKey::Left) dx = -step;
    else if (code == VirtualKey::Right) dx = step;
    else if (code == VirtualKey::Up) dy = -step;
    else if (code == VirtualKey::Down) dy = step;
    else return false;
    if (surface_->gesture().nudge(dx, dy, down(VK_CONTROL))) surface_->update();
    return true;
}

void MaskSession::escape() {
    EditorGesture& gesture = surface_->gesture();
    if (gesture.cancel()) {
    } else if (gesture.selectedMask() != 0) {
        gesture.clearSelection();
    } else if (surface_->model().masks() == before_) {
        cancel();
        return;
    } else {  // изменения молча не теряются
        const std::wstring hint = L"Чтобы выйти без изменений, нажмите «Отмена»";
        page_->Status().Text(hstring{hint});
        ui::announce(page_->Status(), hint);
        return;
    }
    surface_->update();
}

void MaskSession::pickKind(MaskKind kind) {
    if (const std::uint32_t id = surface_->gesture().selectedMask()) surface_->model().setMaskKind(id, kind);
    surface_->setTool(toolOf(kind));
}

void MaskSession::select(std::uint32_t id) {
    if (!done_ || !surface_->loaded()) return;
    surface_->gesture().selectMask(id);
    surface_->update();
}

void MaskSession::add() {
    if (!surface_->loaded()) return;
    surface_->gesture().cancel();
    EditorModel& model = surface_->model();
    const RectI rect = newMaskRect(surface_->canvas().visibleArea(), model.masks().size());
    const std::uint32_t id = model.addMask(maskKindOf(surface_->tool()), rect);
    if (id == 0) return;
    select(id);
    list_->focus(id);
}

void MaskSession::cycleMask(int direction) {
    const auto& masks = surface_->model().masks();
    const std::uint32_t id = stepMask(masks, surface_->gesture().selectedMask(), direction);
    if (id == 0) return;
    const bool fromList = list_->hasFocus();
    select(id);
    if (fromList) list_->focus(id);  // строку объявит сам фокус
    else ui::announce(page_->Status(), maskLabel(masks, id));
}

void MaskSession::removeSelected() {
    if (!surface_->loaded()) return;
    const bool fromList = list_->hasFocus();
    if (!surface_->gesture().removeSelected()) return;
    surface_->update();
    if (fromList) surface_->canvas().focus();
}

void MaskSession::confirmRemoveAll() {
    if (dialog_ || !surface_->loaded() || surface_->model().masks().empty()) return;
    const bool held = page_->RemoveAll().FocusState() != mux::FocusState::Unfocused;
    dialog_ = confirmDialog(page_->Root(), L"Снять все маски?", L"Скрытые участки станут видны в следующих кадрах.",
                            L"Снять все", [weak = weak_from_this(), question = ++question_, held](bool yes) {
                                const auto self = weak.lock();
                                if (!self || self->question_ != question || !self->done_) return;
                                self->dialog_ = nullptr;
                                if (!yes) return;
                                self->surface_->gesture().cancel();
                                self->surface_->gesture().clearSelection();
                                self->surface_->model().removeAllMasks();
                                self->surface_->update();
                                // Диалог вернул фокус выключенной теперь кнопке.
                                if (held) self->surface_->canvas().focus();
                            });
}

void MaskSession::apply() {
    if (!surface_->loaded()) return;
    surface_->gesture().cancel();
    surface_->update();
    if (surface_->renderError()) return;  // сбой наложения: только повтор или отмена
    finish(surface_->model().applyMasks());
}

void MaskSession::refresh() {
    if (!surface_->loaded()) return;
    const EditorModel& model = surface_->model();
    const std::uint32_t selected = surface_->gesture().selectedMask();
    const Mask* mask = model.mask(selected);
    const MaskKind kind = mask ? mask->kind : maskKindOf(surface_->tool());

    page_->Plate().IsChecked(kind == MaskKind::Plate);
    page_->Blur().IsChecked(kind == MaskKind::Blur);
    page_->Pixelate().IsChecked(kind == MaskKind::Pixelate);
    reveal(page_->Warning(), kind != MaskKind::Plate);
    const winrt::Microsoft::UI::Xaml::Controls::Control canvas = surface_->canvas().element();
    yieldFocus(page_->Remove(), mask != nullptr, canvas);
    yieldFocus(page_->RemoveAll(), !model.masks().empty(), canvas);
    page_->Remove().IsEnabled(mask != nullptr);
    page_->RemoveAll().IsEnabled(!model.masks().empty());
    list_->show(model.masks(), selected);
    reveal(page_->Empty(), model.masks().empty());

    const bool source = surface_->showSource();
    const std::wstring title = source ? L"Показать результат" : L"Показать исходник";
    // Подпись пересобирается только при смене: refresh() идёт на каждое движение мыши.
    if (std::wstring_view{mux::Automation::AutomationProperties::GetName(page_->ShowSource())} != title) {
        page_->ShowSource().Content(ui::iconLabel(source ? Icon::EyeOff : Icon::Eye, title, 18));
        ui::describeElement(page_->ShowSource(), title);
    }

    const bool failed = surface_->renderError().has_value();
    yieldFocus(page_->Retry(), failed, canvas);
    yieldFocus(page_->Apply(), !failed, canvas);
    if (failed) {
        const std::wstring text = renderErrorText(*surface_->renderError()) + L" Применить маски нельзя.";
        const bool shown = page_->ErrorBanner().Visibility() == mux::Visibility::Visible;
        reveal(page_->ErrorBanner(), true);
        page_->ErrorText().Text(hstring{text});
        if (!shown) ui::announce(page_->ErrorText(), text, true);
    } else {
        reveal(page_->ErrorBanner(), false);
    }
    page_->Apply().IsEnabled(!failed);

    std::wstring status = L"Участков: " + std::to_wstring(model.masks().size());
    if (source) status += L". Показан исходник, он виден только в этом окне";
    else if (!failed && !surface_->canvas().hasBitmap()) status = L"Готовим предпросмотр…";
    else if (ended_) status = kRecordingEnded;
    page_->Status().Text(hstring{status});
    page_->ZoomFit().Content(winrt::box_value(hstring{surface_->canvas().zoomText()}));
}

}  // namespace sk
