#include "pch.h"
#include "editor_shot.h"

#include "../model/app_controller.h"
#include "editor_mask_list.h"
#include "editor_text.h"

namespace sk {
namespace {

namespace mux = winrt::Microsoft::UI::Xaml;
namespace muxc = winrt::Microsoft::UI::Xaml::Controls;
namespace muxi = winrt::Microsoft::UI::Xaml::Input;
using winrt::hstring;
using winrt::Windows::System::VirtualKey;

bool down(int key) { return (GetKeyState(key) & 0x8000) != 0; }

bool isDrawTool(EditorTool tool) { return inkToolOf(tool) != InkTool::Cursor; }

}  // namespace

void ShotSession::wireChrome() {
    const auto weak = weak_from_this();
    const auto with = [weak](auto action) {
        return [weak, action](auto&&, auto&&) {
            const auto self = weak.lock();
            if (self && self->open_) action(*self);
        };
    };

    StripActions strip;
    strip.pick = [weak](EditorTool tool) { if (const auto self = weak.lock()) self->pick(tool); };
    strip.undo = [weak] { if (const auto self = weak.lock()) self->history(false); };
    strip.redo = [weak] { if (const auto self = weak.lock()) self->history(true); };
    strip.clear = [weak] { if (const auto self = weak.lock()) self->clearDrawings(); };
    strip.canvas = surface_->canvas().element();
    strip_ = ToolStrip::create(page_->Tools(), std::move(strip));

    OptionsActions options;
    options.color = [weak](std::uint32_t argb) { if (const auto self = weak.lock()) self->setColor(argb); };
    options.width = [weak](int value) { if (const auto self = weak.lock()) self->setWidth(value); };
    options.fontSize = [weak](int value) { if (const auto self = weak.lock()) self->setFontSize(value); };
    options.fill = [weak](bool on) { if (const auto self = weak.lock()) self->setFilled(on); };
    options.applyCrop = [weak] { if (const auto self = weak.lock()) self->applyCrop(); };
    options.resetCrop = [weak] {
        const auto self = weak.lock();
        if (!self || !self->open_ || self->busy()) return;
        self->surface_->gesture().resetCrop();
        self->surface_->update();
    };
    options.remove = [weak] { if (const auto self = weak.lock()) self->removeSelected(); };
    options.maskKind = [weak](MaskKind kind) {
        const auto self = weak.lock();
        if (!self || !self->open_ || self->busy()) return;
        self->surface_->model().setMaskKind(self->surface_->gesture().selectedMask(), kind);
        self->surface_->update();
    };
    options.add = [weak] { if (const auto self = weak.lock()) self->addMask(); };
    options.canvas = surface_->canvas().element();
    options_ = OptionsBar::create(page_->Options(), L"Shot", std::move(options));

    ui::describeElement(page_->ZoomIn(), L"Увеличить. Ctrl и колесо мыши");
    ui::describeElement(page_->ZoomOut(), L"Уменьшить. Ctrl и колесо мыши");
    ui::describeElement(page_->ZoomFit(), L"Вписать в окно");
    page_->ZoomIn().Click(with([](ShotSession& self) { self.surface_->canvas().zoomIn(); }));
    page_->ZoomOut().Click(with([](ShotSession& self) { self.surface_->canvas().zoomOut(); }));
    page_->ZoomFit().Click(with([](ShotSession& self) { self.surface_->canvas().fit(); }));

    page_->Copy().Content(ui::iconLabel(Icon::Copy, L"Скопировать"));
    page_->Save().Content(ui::iconLabel(Icon::Save, L"Сохранить"));
    ui::describeElement(page_->Copy(), L"Скопировать", L"Ctrl+C");
    ui::describeElement(page_->Save(), L"Сохранить", L"Ctrl+S");
    page_->Copy().Click(with([](ShotSession& self) { self.exportShot(true); }));
    page_->Save().Click(with([](ShotSession& self) { self.exportShot(false); }));
    page_->Retry().Content(ui::iconLabel(Icon::Refresh, L"Проверить ещё раз"));
    ui::describeElement(page_->Retry(), L"Проверить ещё раз");
    page_->Retry().Click(with([](ShotSession& self) { self.retry(); }));

    ui::describeElement(page_->Reviewed(), L"Проверено");
    ui::describeElement(page_->NothingToHide(), L"Скрывать нечего");
    page_->Reviewed().Click(with([](ShotSession& self) {
        const auto value = self.page_->Reviewed().IsChecked();
        self.gate_.setReviewed(value && value.Value());
        self.refresh();
    }));
    page_->NothingToHide().Click(with([](ShotSession& self) {
        const auto value = self.page_->NothingToHide().IsChecked();
        self.gate_.setNothingToHide(value && value.Value());
        self.refresh();
    }));

    page_->Root().PreviewKeyDown([weak](auto&&, muxi::KeyRoutedEventArgs const& args) {
        const auto self = weak.lock();
        // Вопрос о закрытии разбирает клавиши сам: иначе его Esc, а с ним и Ctrl+Z с Delete, достались бы снимку.
        if (!self || !self->open_ || self->dialog_) return;
        // Удержание Enter или Ctrl+S — один запрос, а не вереница одинаковых файлов.
        const bool held = args.KeyStatus().WasKeyDown && self->holdsExportKey(args.Key());
        if (held || self->key(args.Key())) args.Handled(true);
    });
}

void ShotSession::wireSurface() {
    const auto weak = weak_from_this();
    surface_->events.changed = [weak] { if (const auto self = weak.lock()) self->refresh(); };
    surface_->events.pressed = [weak] {
        const auto self = weak.lock();
        if (!self) return;
        self->lent_ = nullptr;  // пользователь работает с холстом: фокус остаётся на нём
        self->entry_->commit();
    };
    surface_->events.textRequested = [weak](PointF at) {
        const auto self = weak.lock();
        if (self) self->entry_->begin(at, self->styles_.style(InkTool::Text));
        if (self) self->refresh();
    };
    surface_->events.textEdit = [weak](std::uint32_t id) {
        const auto self = weak.lock();
        if (!self) return;
        self->entry_->edit(id);
        self->refresh();
    };
    surface_->events.viewChanged = [weak] {
        const auto self = weak.lock();
        if (!self) return;
        self->entry_->place();
        self->page_->ZoomFit().Content(winrt::box_value(hstring{self->surface_->canvas().zoomText()}));
    };
}

bool ShotSession::holdsExportKey(VirtualKey code) const {
    if (code == VirtualKey::S || code == VirtualKey::C) return down(VK_CONTROL) && !entry_->active();
    if (code != VirtualKey::Enter) return false;
    return page_->Save().FocusState() != mux::FocusState::Unfocused ||
           page_->Copy().FocusState() != mux::FocusState::Unfocused || lent_ != nullptr;
}

bool ShotSession::key(VirtualKey code) {
    const bool control = down(VK_CONTROL), shift = down(VK_SHIFT);
    if (code == VirtualKey::Tab) lent_ = nullptr;  // пользователь сам ведёт фокус дальше
    if (control && code == VirtualKey::S) {
        if (!entry_->active()) exportShot(false);
        else  // поле ввода убирается не посреди разбора его же клавиши
            app().post([weak = weak_from_this(), generation = generation_] {
                const auto self = weak.lock();
                if (self && self->generation_ == generation) self->exportShot(false);
            });
        return true;
    }
    if (entry_->active()) {
        // Остальное принадлежит полю ввода; если фокус ушёл на кнопки, Esc всё равно отменяет подпись.
        if (code != VirtualKey::Escape || entry_->hasFocus()) return false;
        entry_->cancel();
        surface_->update();
        return true;
    }
    if (control && code == VirtualKey::C) {
        exportShot(true);
        return true;
    }
    if (control && code == VirtualKey::Z) {
        history(shift);
        return true;
    }
    if (control && code == VirtualKey::Y) {
        history(true);
        return true;
    }
    if (code == VirtualKey::Delete) {
        removeSelected();
        return true;
    }
    if (code == VirtualKey::Escape) {
        escape();
        return true;
    }
    // Enter, стрелки и Page Up/Down действуют только на холсте: на кнопках они остаются обычной клавиатурой.
    if (busy() || surface_->canvas().element().FocusState() == mux::FocusState::Unfocused) return false;
    const EditorTool tool = surface_->tool();
    if (code == VirtualKey::Enter && tool == EditorTool::Text) {
        placeText();
        return true;
    }
    if (code == VirtualKey::Enter && tool == EditorTool::Crop) {
        if (surface_->gesture().cropPending()) applyCrop();
        else startCrop();
        return true;
    }
    // У «Обрезки» перебор выключен: смена инструмента сбросила бы непринятую рамку.
    if ((code == VirtualKey::PageUp || code == VirtualKey::PageDown) && tool != EditorTool::Crop) {
        cycleMask(code == VirtualKey::PageUp ? -1 : 1);
        return true;
    }
    const int step = shift ? 10 : 1;
    int dx = 0, dy = 0;
    if (code == VirtualKey::Left) dx = -step;
    else if (code == VirtualKey::Right) dx = step;
    else if (code == VirtualKey::Up) dy = -step;
    else if (code == VirtualKey::Down) dy = step;
    else return false;
    if (startCrop()) return true;  // рамки ещё нет: первая стрелка только показывает её
    if (surface_->gesture().nudge(dx, dy, control)) surface_->update();
    return true;
}

void ShotSession::escape() {
    EditorGesture& gesture = surface_->gesture();
    if (gesture.cancel()) {
    } else if (surface_->tool() == EditorTool::Crop && gesture.cropPending()) {
        gesture.syncCrop();
    } else if (gesture.selectedMask() != 0 || gesture.selectedShape() != 0) {
        gesture.clearSelection();
    } else {
        requestClose();  // при несохранённом спросит, молча не закроет
        return;
    }
    surface_->update();
}

void ShotSession::pick(EditorTool tool) {
    if (!open_ || busy()) return;
    entry_->commit();
    status_.clear();
    surface_->setTool(tool);
    if (tool != EditorTool::Crop) return;
    const auto focused = muxi::FocusManager::GetFocusedElement(page_->Root().XamlRoot()).try_as<muxc::Control>();
    if (!focused || focused.FocusState() != mux::FocusState::Keyboard) return;
    // Обрезка выбрана с клавиатуры: сразу есть что двигать стрелками.
    surface_->canvas().focus();
    startCrop();
}

bool ShotSession::startCrop() {
    if (!surface_->gesture().startCrop(surface_->canvas().visibleArea())) return false;
    surface_->update();
    say(L"Рамка обрезки: стрелки двигают, Ctrl меняет размер, Enter применяет");
    return true;
}

void ShotSession::placeText() {
    const RectI area = surface_->canvas().visibleArea();
    surface_->events.textRequested({area.x + area.w / 2.0f, area.y + area.h / 2.0f});
}

void ShotSession::addMask() {
    if (!open_ || busy() || !isMaskTool(surface_->tool())) return;
    entry_->commit();
    surface_->gesture().cancel();
    EditorModel& model = surface_->model();
    const RectI rect = newMaskRect(surface_->canvas().visibleArea(), model.masks().size());
    const std::uint32_t id = model.addMask(maskKindOf(surface_->tool()), rect);
    if (id == 0) return;
    surface_->gesture().selectMask(id);
    surface_->canvas().focus();
    surface_->update();  // новая ревизия масок снимает «Проверено»
    say(maskLabel(model.masks(), id) + L". Стрелки двигают, Ctrl меняет размер");
}

void ShotSession::cycleMask(int direction) {
    const std::uint32_t id = stepMask(surface_->model().masks(), surface_->gesture().selectedMask(), direction);
    if (id == 0) return;
    // У инструментов рисования выделения участка нет: перебор переводит в «Выделить объект».
    if (!isMaskTool(surface_->tool())) surface_->setTool(EditorTool::Select);
    surface_->gesture().selectMask(id);
    surface_->update();
    say(maskLabel(surface_->model().masks(), id));
}

void ShotSession::history(bool redo) {
    if (!open_ || busy()) return;
    entry_->commit();
    surface_->gesture().cancel();
    if (redo) surface_->model().redo();
    else surface_->model().undo();
    surface_->gesture().syncCrop();
    surface_->update();
}

void ShotSession::clearDrawings() {
    if (!open_ || busy()) return;
    entry_->cancel();
    surface_->gesture().cancel();
    surface_->model().clearDrawings();
    surface_->update();
}

void ShotSession::removeSelected() {
    if (!open_ || busy()) return;
    if (surface_->gesture().removeSelected()) surface_->update();
}

std::optional<InkTool> ShotSession::styleTool() const {
    if (entry_->active()) return InkTool::Text;
    if (const InkShape* shape = surface_->model().shape(surface_->gesture().selectedShape())) return shape->tool;
    if (isDrawTool(surface_->tool())) return inkToolOf(surface_->tool());
    return std::nullopt;
}

void ShotSession::restyle(const InkStyle& style) {
    EditorModel& model = surface_->model();
    const std::uint32_t id = surface_->gesture().selectedShape();
    model.setStyle(id, style);
    if (const InkShape* shape = model.shape(id); shape && shape->tool == InkTool::Text)
        model.setTextSize(id, measureLabel(shape->text, shape->style.fontSize));
}

void ShotSession::setColor(std::uint32_t argb) {
    if (!open_ || busy()) return;
    const auto tool = styleTool();
    if (!tool) return;
    styles_.setColor(*tool, argb);
    if (entry_->active()) {
        InkStyle style = entry_->style();
        style.color = argb;
        entry_->restyle(style);
    } else if (const InkShape* shape = surface_->model().shape(surface_->gesture().selectedShape())) {
        InkStyle style = shape->style;
        style.color = argb;
        restyle(style);
    }
    surface_->gesture().setStyle(styles_.style(*tool));
    surface_->update();
}

void ShotSession::setWidth(int logical) {
    if (!open_ || busy()) return;
    const auto tool = styleTool();
    if (!tool) return;
    styles_.setWidth(*tool, logical);
    if (const InkShape* shape = surface_->model().shape(surface_->gesture().selectedShape()))
        restyle(styles_.withWidth(*shape, logical));
    surface_->gesture().setStyle(styles_.style(*tool));
    surface_->update();
}

void ShotSession::setFilled(bool on) {
    if (!open_ || busy()) return;
    const auto tool = styleTool();
    styles_.setFilled(on);
    if (const InkShape* shape = surface_->model().shape(surface_->gesture().selectedShape())) {
        InkStyle style = shape->style;
        style.filled = on;
        restyle(style);
    }
    if (tool) surface_->gesture().setStyle(styles_.style(*tool));
    surface_->update();
}

void ShotSession::setFontSize(int logical) {
    if (!open_ || busy()) return;
    styles_.setFontSize(logical);
    if (entry_->active()) {
        InkStyle style = entry_->style();
        style.fontSize = styles_.style(InkTool::Text).fontSize;
        entry_->restyle(style);
    } else if (const InkShape* shape = surface_->model().shape(surface_->gesture().selectedShape())) {
        restyle(styles_.withFontSize(*shape, logical));
    }
    surface_->update();
}

void ShotSession::applyCrop() {
    if (!open_ || busy()) return;
    surface_->gesture().applyCrop();
    surface_->update();
    say(surface_->model().crop() ? L"Обрезка применена" : L"Снимок целиком");
}

}  // namespace sk
