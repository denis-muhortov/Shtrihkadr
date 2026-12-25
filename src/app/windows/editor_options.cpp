#include "pch.h"
#include "editor_options.h"

#include "editor_overlay.h"

namespace sk {
namespace {

namespace mux = winrt::Microsoft::UI::Xaml;
namespace muxc = winrt::Microsoft::UI::Xaml::Controls;
using winrt::hstring;

constexpr int kWidths[] = {2, 4, 8};
constexpr int kFontSizes[] = {16, 20, 28, 40, 56};

const wchar_t* widthName(int width) {
    if (width <= 2) return L"Тонкая";
    return width >= 8 ? L"Толстая" : L"Средняя";
}

void identify(mux::DependencyObject const& element, const std::wstring& id) {
    mux::Automation::AutomationProperties::SetAutomationId(element.as<mux::UIElement>(), hstring{id});
}

void reveal(mux::UIElement const& element, bool on) {
    element.Visibility(on ? mux::Visibility::Visible : mux::Visibility::Collapsed);
}

void relabel(muxc::Button const& button, Icon icon, const std::wstring& title, const std::wstring& name) {
    // show() идёт на каждое движение мыши: подпись пересобирается только при смене.
    if (std::wstring_view{mux::Automation::AutomationProperties::GetName(button)} == name) return;
    button.Content(ui::iconLabel(icon, title, 18));
    ui::describeElement(button, name);
}

void open(muxc::MenuFlyout const& menu, muxc::Button const& anchor) {
    if (ui::closedNow(anchor)) return;
    menu.Placement(muxc::Primitives::FlyoutPlacementMode::BottomEdgeAlignedLeft);
    menu.ShowAt(anchor);
}

}  // namespace

std::shared_ptr<OptionsBar> OptionsBar::create(muxc::StackPanel const& host, std::wstring_view idPrefix,
                                               OptionsActions actions) {
    auto bar = std::shared_ptr<OptionsBar>(new OptionsBar(std::move(actions)));
    bar->build(host, idPrefix);
    return bar;
}

void OptionsBar::build(muxc::StackPanel const& host, std::wstring_view idPrefix) {
    prefix_ = idPrefix;
    const auto weak = weak_from_this();
    const auto button = [&](Icon icon, const wchar_t* title, const wchar_t* id, auto action) {
        auto created = ui::textButton(icon, title, L"SkTextButton", [weak, action] {
            if (const auto self = weak.lock()) action(*self);
        });
        identify(created, prefix_ + id);
        return created;
    };
    color_ = button(Icon::Color, L"Цвет", L"Color", [](OptionsBar& self) { self.openColors(); });
    width_ = button(Icon::StrokeWidth, L"Толщина", L"Width", [](OptionsBar& self) { self.openWidths(); });
    fill_ = editorToggle(Icon::Fill, L"Заливка", prefix_ + L"Fill", [weak] {
        const auto self = weak.lock();
        if (!self) return;
        const bool on = self->fill_.IsChecked() && self->fill_.IsChecked().Value();
        if (self->actions_.fill) self->actions_.fill(on);
    });
    font_ = button(Icon::Text, L"Размер текста", L"FontSize", [](OptionsBar& self) { self.openFontSizes(); });
    add_ = button(Icon::Plus, L"Добавить участок", L"MaskAdd",
                  [](OptionsBar& self) { if (self.actions_.add) self.actions_.add(); });
    ui::describeElement(add_, L"Добавить участок");
    kind_ = button(Icon::Mask, L"Плашка", L"MaskKind", [](OptionsBar& self) { self.openKinds(); });
    apply_ = button(Icon::Check, L"Применить обрезку", L"CropApply",
                    [](OptionsBar& self) { if (self.actions_.applyCrop) self.actions_.applyCrop(); });
    reset_ = button(Icon::Restore, L"Сбросить обрезку", L"CropReset",
                    [](OptionsBar& self) { if (self.actions_.resetCrop) self.actions_.resetCrop(); });
    remove_ = button(Icon::Trash, L"Удалить выбранное", L"Delete",
                     [](OptionsBar& self) { if (self.actions_.remove) self.actions_.remove(); });
    note_ = ui::text(L"", L"SkCaption");
    note_.VerticalAlignment(mux::VerticalAlignment::Center);
    note_.MaxWidth(360);
    identify(note_, prefix_ + L"Hint");

    const auto children = host.Children();
    for (const mux::UIElement& element : {mux::UIElement(color_), mux::UIElement(width_), mux::UIElement(fill_),
                                          mux::UIElement(font_), mux::UIElement(add_), mux::UIElement(kind_),
                                          mux::UIElement(apply_), mux::UIElement(reset_), mux::UIElement(remove_),
                                          mux::UIElement(note_)})
        children.Append(element);
}

void OptionsBar::show(const OptionsState& state) {
    state_ = state;
    const bool canReset = state.cropPending || state.cropSet;
    const auto keep = [this](muxc::Control const& button, bool stays) { yieldFocus(button, stays, actions_.canvas); };
    keep(color_, state.color);
    keep(width_, state.width);
    keep(fill_, state.fill);
    keep(font_, state.fontSize);
    keep(add_, state.add);
    keep(kind_, state.maskKind.has_value());
    keep(apply_, state.crop && state.cropPending);
    keep(reset_, state.crop && canReset);
    keep(remove_, state.removable);
    reveal(add_, state.add);
    reveal(color_, state.color);
    reveal(width_, state.width);
    reveal(fill_, state.fill);
    reveal(font_, state.fontSize);
    reveal(kind_, state.maskKind.has_value());
    reveal(apply_, state.crop);
    reveal(reset_, state.crop);
    reveal(remove_, state.removable);

    if (state.color) {
        const std::wstring name = swatchName(state.argb);
        relabel(color_, Icon::Color, name, L"Цвет: " + name);
        color_.Content().as<muxc::StackPanel>().Children().GetAt(0).as<muxc::IconElement>().Foreground(
            argbBrush(state.argb));
    }
    if (state.width) {
        const std::wstring name = widthName(state.widthValue);
        relabel(width_, Icon::StrokeWidth, name, L"Толщина: " + name);
    }
    if (state.fill) fill_.IsChecked(state.filled);
    if (state.fontSize) {
        const std::wstring value = std::to_wstring(state.fontValue);
        relabel(font_, Icon::Text, value, L"Размер текста: " + value);
    }
    if (state.maskKind) {
        const std::wstring name = maskKindName(*state.maskKind);
        relabel(kind_, maskKindIcon(*state.maskKind), name, L"Вид выбранной маски: " + name);
    }
    apply_.IsEnabled(state.cropPending);
    reset_.IsEnabled(canReset);

    const std::wstring note = state.maskWarning ? std::wstring(kMaskWarning) : state.hint;
    note_.Text(hstring{note});
    reveal(note_, !note.empty());
}

void OptionsBar::openColors() {
    const auto menu = ui::makeMenu(color_, prefix_ + L"Color");
    for (const SwatchColor& swatch : kSwatches) {
        const auto item = ui::menuToggle(Icon::Color, swatch.name, swatch.argb == state_.argb,
                                         [weak = weak_from_this(), argb = swatch.argb] {
                                             const auto self = weak.lock();
                                             if (self && self->actions_.color) self->actions_.color(argb);
                                         });
        item.Icon().Foreground(argbBrush(swatch.argb));
        identify(item, prefix_ + L"Color" + std::to_wstring(&swatch - kSwatches));
        menu.Items().Append(item);
    }
    open(menu, color_);
}

void OptionsBar::openWidths() {
    const auto menu = ui::makeMenu(width_, prefix_ + L"Width");
    for (const int width : kWidths) {
        const auto item = ui::menuToggle(Icon::StrokeWidth, widthName(width), width == state_.widthValue,
                                         [weak = weak_from_this(), width] {
                                             const auto self = weak.lock();
                                             if (self && self->actions_.width) self->actions_.width(width);
                                         });
        identify(item, prefix_ + L"Width" + std::to_wstring(width));
        menu.Items().Append(item);
    }
    open(menu, width_);
}

void OptionsBar::openFontSizes() {
    const auto menu = ui::makeMenu(font_, prefix_ + L"FontSize");
    for (const int size : kFontSizes) {
        const auto item = ui::menuToggle(Icon::Text, std::to_wstring(size), size == state_.fontValue,
                                         [weak = weak_from_this(), size] {
                                             const auto self = weak.lock();
                                             if (self && self->actions_.fontSize) self->actions_.fontSize(size);
                                         });
        identify(item, prefix_ + L"FontSize" + std::to_wstring(size));
        menu.Items().Append(item);
    }
    open(menu, font_);
}

void OptionsBar::openKinds() {
    const auto menu = ui::makeMenu(kind_, prefix_ + L"MaskKind");
    for (const MaskKind kind : {MaskKind::Plate, MaskKind::Blur, MaskKind::Pixelate}) {
        std::wstring title = maskKindName(kind);
        if (kind != MaskKind::Plate) title += std::wstring(L". ") + kMaskWarning;
        const auto item = ui::menuToggle(maskKindIcon(kind), title, kind == state_.maskKind,
                                         [weak = weak_from_this(), kind] {
                                             const auto self = weak.lock();
                                             if (self && self->actions_.maskKind) self->actions_.maskKind(kind);
                                         });
        identify(item, prefix_ + L"MaskKind" + std::to_wstring(static_cast<int>(kind)));
        menu.Items().Append(item);
    }
    open(menu, kind_);
}

}  // namespace sk
