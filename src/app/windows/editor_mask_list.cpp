#include "pch.h"
#include "editor_mask_list.h"

#include "../model/messages.h"

namespace sk {
namespace {

namespace mux = winrt::Microsoft::UI::Xaml;
namespace muxc = winrt::Microsoft::UI::Xaml::Controls;
using winrt::hstring;

}  // namespace

std::wstring maskLabel(const std::vector<Mask>& masks, std::uint32_t id) {
    for (std::size_t i = 0; i < masks.size(); ++i) {
        const Mask& mask = masks[i];
        if (mask.id != id) continue;
        std::wstring name = L"Участок " + std::to_wstring(i + 1) + L", " + maskKindName(mask.kind) + L", " +
                            sizeText({mask.rect.w, mask.rect.h});
        if (mask.kind != MaskKind::Plate) name += std::wstring(L". ") + kMaskWarning;
        return name;
    }
    return {};
}

std::shared_ptr<MaskList> MaskList::create(muxc::StackPanel const& host, std::function<void(std::uint32_t)> pick) {
    auto list = std::shared_ptr<MaskList>(new MaskList(std::move(pick)));
    list->host_ = host;
    return list;
}

MaskList::Row MaskList::makeRow(std::uint32_t id) {
    Row row;
    row.id = id;
    row.button = muxc::Primitives::ToggleButton();
    row.button.Style(ui::style(L"SkIconToggle"));
    row.button.HorizontalAlignment(mux::HorizontalAlignment::Stretch);
    row.button.HorizontalContentAlignment(mux::HorizontalAlignment::Stretch);
    mux::Automation::AutomationProperties::SetAutomationId(row.button, hstring{L"MaskItem" + std::to_wstring(id)});

    muxc::Grid content;
    content.ColumnSpacing(8);
    for (const auto& width : {mux::GridLengthHelper::Auto(), mux::GridLength{1, mux::GridUnitType::Star},
                              mux::GridLengthHelper::Auto()}) {
        muxc::ColumnDefinition column;
        column.Width(width);
        content.ColumnDefinitions().Append(column);
    }
    row.icon = makeIcon(Icon::Mask, 18);
    muxc::StackPanel text;
    row.title = muxc::TextBlock();  // без стиля: цвет наследуется от отмеченной кнопки
    row.size = muxc::TextBlock();
    row.size.FontSize(12);
    text.Children().Append(row.title);
    text.Children().Append(row.size);
    const auto mark = makeIcon(Icon::Check, 16);  // выбор виден не только подложкой
    row.mark = mark;
    muxc::Grid::SetColumn(text, 1);
    muxc::Grid::SetColumn(mark, 2);
    content.Children().Append(row.icon);
    content.Children().Append(text);
    content.Children().Append(mark);
    row.button.Content(content);

    const auto choose = [weak = weak_from_this(), id](auto&&, auto&&) {
        const auto self = weak.lock();
        if (self && self->pick_) self->pick_(id);
    };
    row.button.Click(choose);  // повторный щелчок не снимает выбор: show() вернёт отметку
    row.button.GotFocus(choose);
    return row;
}

bool MaskList::sameRows(const std::vector<Mask>& masks) const {
    if (rows_.size() != masks.size()) return false;
    for (std::size_t i = 0; i < masks.size(); ++i)
        if (rows_[i].id != masks[i].id) return false;
    return true;
}

void MaskList::show(const std::vector<Mask>& masks, std::uint32_t selected) {
    if (!sameRows(masks)) {
        const bool focused = hasFocus();
        clear();
        for (const Mask& mask : masks) {
            rows_.push_back(makeRow(mask.id));
            host_.Children().Append(rows_.back().button);
        }
        if (focused) focus(selected);
    }
    for (std::size_t i = 0; i < masks.size(); ++i) {
        const Mask& mask = masks[i];
        const Row& row = rows_[i];
        const std::wstring title = std::to_wstring(i + 1) + L". " + maskKindName(mask.kind);
        const std::wstring size = sizeText({mask.rect.w, mask.rect.h});
        const bool chosen = mask.id == selected;
        row.title.Text(hstring{title});
        row.size.Text(hstring{size});
        const auto glyph = winrt::to_hstring(iconInfo(maskKindIcon(mask.kind)).file);
        if (row.icon.Glyph() != glyph) row.icon.Glyph(glyph);
        row.button.IsChecked(chosen);
        row.mark.Opacity(chosen ? 1.0 : 0.0);
        ui::describeElement(row.button, maskLabel(masks, mask.id));
    }
}

void MaskList::clear() {
    rows_.clear();
    host_.Children().Clear();
}

bool MaskList::hasFocus() const {
    for (const Row& row : rows_)
        if (row.button.FocusState() != mux::FocusState::Unfocused) return true;
    return false;
}

bool MaskList::focus(std::uint32_t id) {
    for (const Row& row : rows_) {
        if (row.id != id) continue;
        row.button.UpdateLayout();  // новая строка ещё не в дереве и фокус бы не приняла
        row.button.Focus(mux::FocusState::Keyboard);
        return true;
    }
    return false;
}

}  // namespace sk
