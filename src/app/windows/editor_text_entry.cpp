#include "pch.h"
#include "editor_text_entry.h"

#include <algorithm>

#include "../model/app_controller.h"
#include "editor_text.h"

namespace sk {
namespace {

namespace mux = winrt::Microsoft::UI::Xaml;
namespace muxc = winrt::Microsoft::UI::Xaml::Controls;
namespace muxi = winrt::Microsoft::UI::Xaml::Input;
using winrt::Windows::System::VirtualKey;

constexpr double kInset = 11;  // поле TextBox слева от текста

}  // namespace

std::shared_ptr<TextEntry> TextEntry::create(std::shared_ptr<EditorSurface> const& surface, std::wstring_view id) {
    return std::shared_ptr<TextEntry>(new TextEntry(surface, id));
}

bool TextEntry::hasFocus() const { return box_ && box_.FocusState() != mux::FocusState::Unfocused; }

bool TextEntry::pending() const {
    if (!box_) return false;
    const std::wstring value = text();
    if (shape_ == 0) return !value.empty();
    const auto surface = surface_.lock();
    if (!surface || !surface->loaded()) return false;
    const InkShape* shape = surface->model().shape(shape_);
    return shape && (shape->text != value || shape->style != style_);
}

void TextEntry::begin(PointF at, const InkStyle& style) {
    commit();
    style_ = style;
    at_ = {at.x, at.y - style.fontSize * 0.66f};  // щелчок приходится на середину строки
    shape_ = 0;
    open({});
}

void TextEntry::edit(std::uint32_t shape) {
    commit();
    const auto surface = surface_.lock();
    if (!surface || !surface->loaded()) return;
    const InkShape* found = surface->model().shape(shape);
    if (!found || found->points.empty()) return;
    style_ = found->style;
    at_ = found->points.front();
    shape_ = shape;
    open(found->text);
}

void TextEntry::open(const std::wstring& initial) {
    const auto surface = surface_.lock();
    if (!surface) return;
    box_ = muxc::TextBox();
    box_.AcceptsReturn(true);
    box_.TextWrapping(mux::TextWrapping::NoWrap);
    box_.MinWidth(140);
    box_.MaxWidth(520);
    box_.FontFamily(mux::Media::FontFamily(L"Segoe UI"));
    box_.FontWeight(winrt::Windows::UI::Text::FontWeight{600});
    box_.PlaceholderText(L"Подпись · Ctrl+Enter");
    box_.Text(winrt::hstring{initial});
    mux::Automation::AutomationProperties::SetAutomationId(box_, winrt::hstring{id_});
    mux::Automation::AutomationProperties::SetName(box_, L"Текст подписи. Ctrl+Enter завершает ввод");
    box_.PreviewKeyDown([weak = weak_from_this()](auto&&, muxi::KeyRoutedEventArgs const& args) {
        const auto self = weak.lock();
        if (!self) return;
        const bool escape = args.Key() == VirtualKey::Escape;
        const bool enter = args.Key() == VirtualKey::Enter && (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (!escape && !enter) return;
        args.Handled(true);
        // Поле убирается следующим сообщением: сейчас оно само обрабатывает клавишу.
        app().post([weak, escape, box = self->box_] {
            const auto entry = weak.lock();
            if (!entry || entry->box_ != box) return;
            if (escape) entry->cancel();
            else entry->commit();
            const auto target = entry->surface_.lock();
            if (!target) return;
            target->canvas().focus();
            target->update();  // после отмены строка свойств тоже меняется
        });
    });
    box_.Loaded([](auto&& sender, auto&&) {
        const auto box = sender.template as<muxc::TextBox>();
        box.Focus(mux::FocusState::Programmatic);
        box.SelectionStart(static_cast<std::int32_t>(box.Text().size()));
    });
    surface->canvas().floating().Children().Append(box_);
    place();
}

void TextEntry::place() {
    const auto surface = surface_.lock();
    if (!box_ || !surface) return;
    const PointF at = surface->canvas().toScreen(at_);
    // Мелкий масштаб не должен делать набор нечитаемым.
    box_.FontSize(std::clamp(static_cast<double>(style_.fontSize * surface->canvas().scale()), 12.0, 96.0));
    muxc::Canvas::SetLeft(box_, static_cast<double>(at.x) - kInset);
    muxc::Canvas::SetTop(box_, static_cast<double>(at.y) - 6);
}

void TextEntry::restyle(const InkStyle& style) {
    style_.color = style.color;
    style_.fontSize = style.fontSize;
    place();
}

std::wstring TextEntry::text() const {
    std::wstring value{box_.Text()};
    std::replace(value.begin(), value.end(), L'\r', L'\n');
    while (!value.empty() && (value.back() == L'\n' || value.back() == L' ')) value.pop_back();
    return value;
}

void TextEntry::close() {
    const auto box = std::exchange(box_, nullptr);
    const auto surface = surface_.lock();
    if (!box || !surface) return;
    const auto children = surface->canvas().floating().Children();
    std::uint32_t index = 0;
    if (children.IndexOf(box, index)) children.RemoveAt(index);
}

void TextEntry::commit() {
    if (!box_) return;
    const std::wstring value = text();
    close();
    const auto surface = surface_.lock();
    if (!surface || !surface->loaded()) return;
    EditorModel& model = surface->model();
    std::uint32_t id = shape_;
    if (id == 0) {
        id = model.addText(style_, at_, value);
    } else if (value.empty()) {
        model.erase(id);
        id = 0;
    } else {
        if (const InkShape* shape = model.shape(id); shape && shape->style != style_) model.setStyle(id, style_);
        model.setText(id, value);
    }
    if (const InkShape* shape = model.shape(id))
        model.setTextSize(id, measureLabel(shape->text, shape->style.fontSize));
    surface->update();
}

void TextEntry::cancel() { close(); }

}  // namespace sk
