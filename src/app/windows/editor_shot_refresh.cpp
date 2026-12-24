#include "pch.h"
#include "editor_shot.h"

#include "../controls/ui_kit.h"

namespace sk {
namespace {

namespace mux = winrt::Microsoft::UI::Xaml;
using winrt::hstring;

bool isDrawTool(EditorTool tool) { return inkToolOf(tool) != InkTool::Cursor; }

}  // namespace

void ShotSession::say(std::wstring message, bool important) {
    status_ = std::move(message);
    page_->Status().Text(hstring{status_});
    ui::announce(page_->Status(), status_, important);
}

void ShotSession::refreshOptions() {
    const EditorModel& model = surface_->model();
    const EditorGesture& gesture = surface_->gesture();
    const EditorTool tool = surface_->tool();
    const InkShape* shape = model.shape(gesture.selectedShape());
    const Mask* mask = model.mask(gesture.selectedMask());

    OptionsState state;
    if (const auto style = styleTool()) {
        state.color = true;
        state.width = *style != InkTool::Text;
        state.fontSize = *style == InkTool::Text;
        state.fill = *style == InkTool::Rectangle || *style == InkTool::Ellipse;
        state.argb = entry_->active() ? entry_->style().color : shape ? shape->style.color : styles_.color(*style);
        state.widthValue = shape ? styles_.widthOf(*shape) : styles_.width(*style);
        state.filled = shape ? shape->style.filled : styles_.filled();
        state.fontValue = shape && !entry_->active() ? styles_.fontSizeOf(*shape) : styles_.fontSize();
    }
    state.crop = tool == EditorTool::Crop;
    state.cropPending = gesture.cropPending();
    state.cropSet = model.crop().has_value();
    state.removable = shape || mask;
    state.add = isMaskTool(tool);
    if (mask) state.maskKind = mask->kind;
    state.maskWarning = tool == EditorTool::Blur || tool == EditorTool::Pixelate ||
                        (mask && mask->kind != MaskKind::Plate);
    if (tool == EditorTool::Crop)
        state.hint = L"Обведите часть или двигайте рамку стрелками (Ctrl — размер) и примените";
    else if (tool == EditorTool::Text) state.hint = L"Щелчок или Enter на снимке ставит подпись, Ctrl+Enter завершает";
    else if (tool == EditorTool::Plate)
        state.hint = L"Обведите участок, который нужно скрыть, или добавьте его кнопкой";
    else if (tool == EditorTool::Eraser) state.hint = L"Ластик убирает пояснения, маски он не затрагивает";
    else if (tool == EditorTool::Select && !shape && !mask)
        state.hint = model.masks().empty() ? L"Щёлкните по объекту, чтобы изменить его"
                                           : L"Щёлкните по объекту или выберите участок клавишами Page Up и Page Down";
    options_->show(state);
}

void ShotSession::refreshReview() {
    const bool scratch = gate_.rule() == ShotRule::ReviewFromScratch;
    page_->ReviewBanner().Visibility(gate_.required() ? mux::Visibility::Visible : mux::Visibility::Collapsed);
    if (!gate_.required()) return;
    page_->ReviewTitle().Text(scratch ? L"Маски нужно проверить заново" : L"Проверьте снимок");
    page_->ReviewText().Text(
        scratch ? L"Поставьте плашки на чувствительные поля или отметьте, что скрывать нечего. "
                  L"До этого сохранить и скопировать нельзя."
                : L"Маски перенесены на снимок. Убедитесь, что всё нужное скрыто.");
    const auto& masks = surface_->model().masks();
    const bool ready = !busy() && surface_->upToDate();
    page_->Reviewed().IsEnabled(ready && gate_.canReview(masks));
    page_->Reviewed().IsChecked(gate_.reviewed());
    page_->NothingToHide().Visibility(scratch ? mux::Visibility::Visible : mux::Visibility::Collapsed);
    page_->NothingToHide().IsEnabled(ready && gate_.canDeclareNothing(masks));
    page_->NothingToHide().IsChecked(gate_.nothingToHide());
}

void ShotSession::refresh() {
    if (!open_ || !surface_->loaded()) return;
    const EditorModel& model = surface_->model();
    if (model.maskRevision() != maskRevision_) {  // подтверждение относилось к прежним маскам
        maskRevision_ = model.maskRevision();
        gate_.masksChanged();
    }
    if (model.revision() != seenRevision_) {
        seenRevision_ = model.revision();
        status_.clear();
    }
    if (isDrawTool(surface_->tool())) surface_->gesture().setStyle(styles_.style(inkToolOf(surface_->tool())));

    strip_->show(surface_->tool(), model.canUndo(), model.canRedo(), !model.ink().shapes().empty(), !busy());
    refreshOptions();
    refreshReview();

    std::wstring error;
    if (surface_->renderError()) error = renderErrorText(*surface_->renderError());
    else if (exportError_) error = renderErrorText(*exportError_);
    const bool failed = !error.empty();
    const bool shown = page_->ErrorBanner().Visibility() == mux::Visibility::Visible;
    const winrt::Microsoft::UI::Xaml::Controls::Control canvas = surface_->canvas().element();
    yieldFocus(page_->Retry(), failed, canvas);
    page_->ErrorBanner().Visibility(failed ? mux::Visibility::Visible : mux::Visibility::Collapsed);
    if (failed) {
        const std::wstring text = error + L" Сохранение и копирование недоступны.";
        page_->ErrorText().Text(hstring{text});
        if (!shown) ui::announce(page_->ErrorText(), text, true);
    }

    const bool can = !busy() && allowed();
    yieldFocus(page_->Save(), can, canvas);
    yieldFocus(page_->Copy(), can, canvas);
    page_->Save().IsEnabled(can);
    page_->Copy().IsEnabled(can);
    page_->ZoomFit().Content(winrt::box_value(hstring{surface_->canvas().zoomText()}));

    std::wstring footer = status_;
    if (footer.empty()) {
        if (!surface_->canvas().hasBitmap() && !failed) footer = L"Готовим предпросмотр…";
        else if (!captured_ && !model.masks().empty()) footer = L"Исходный файл останется без изменений";
        else footer = std::wstring(L"Инструмент: ") + editorToolName(surface_->tool());
    }
    page_->Status().Text(hstring{footer});

    // Экспорт кончился: фокус возвращается нажатой кнопке, если с холста его никуда не уводили.
    if (!busy() && lent_ && lent_.IsEnabled()) {
        const auto back = std::exchange(lent_, nullptr);
        if (canvas.FocusState() != mux::FocusState::Unfocused)
            back.Focus(lentState_ == mux::FocusState::Unfocused ? mux::FocusState::Programmatic : lentState_);
    }
}

}  // namespace sk
