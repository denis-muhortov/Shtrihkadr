#include "pch.h"
#include "card_view.h"

#include <algorithm>
#include <string>

#include "../controls/ui_kit.h"
#include "card_wrap.h"

namespace sk::card {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using winrt::hstring;

constexpr std::size_t kMaxActions = 4;
constexpr int kPictureSide = 320;

struct Look {
    Icon icon;
    std::wstring_view brush;
};

Look look(CardKind kind) {
    switch (kind) {
    case CardKind::Success: return {Icon::Check, L"SkAccentBrush"};
    case CardKind::Attention: return {Icon::Warning, L"SkPauseForeBrush"};
    case CardKind::Error: return {Icon::Error, L"SkDangerBrush"};
    case CardKind::Info: break;
    }
    return {Icon::Info, L"SkAccentBrush"};
}

void identify(DependencyObject const& element, const std::wstring& id) {
    Automation::AutomationProperties::SetAutomationId(element.as<UIElement>(), hstring{id});
}

void place(Grid const& grid, FrameworkElement const& child, int row, int column, int span = 1) {
    Grid::SetRow(child, row);
    Grid::SetColumn(child, column);
    Grid::SetColumnSpan(child, span);
    grid.Children().Append(child);
}

FrameworkElement picture(const CardContent& content, bool beside) {
    Controls::Image image;
    image.Source(ui::toBitmap(content.picture, kPictureSide));
    image.Stretch(Media::Stretch::Uniform);
    image.MaxHeight(beside ? 72 : 160);
    image.MaxWidth(beside ? 72 : kPictureSide);
    Automation::AutomationProperties::SetName(image, L"Миниатюра");
    Border frame;
    frame.CornerRadius({8, 8, 8, 8});
    frame.HorizontalAlignment(HorizontalAlignment::Left);
    frame.VerticalAlignment(VerticalAlignment::Top);
    frame.Child(image);
    return frame;
}

FrameworkElement message(const CardContent& content, const std::function<void()>& selecting) {
    auto text = ui::text(content.text, L"SkText");
    text.IsTextSelectionEnabled(true);
    identify(text, L"CardText-" + std::wstring{winrt::to_hstring(content.tag)});
    // Щелчок по карточке не отбирает ввод; для выделения и Ctrl+C окно активируется явно.
    text.AddHandler(UIElement::PointerPressedEvent(),
                    winrt::box_value(Input::PointerEventHandler{[selecting](auto&&, auto&&) { selecting(); }}), true);
    ScrollViewer scroller;
    scroller.MaxHeight(160);
    scroller.Content(text);
    return scroller;
}

}  // namespace

std::wstring spokenTitle(const CardContent& content) {
    if (content.kind == CardKind::Error) return L"Ошибка: " + content.title;
    if (content.kind == CardKind::Attention) return L"Внимание: " + content.title;
    return content.title;
}

CardElement buildCard(const CardContent& content, FrameworkElement const& theme, CardEvents events) {
    CardElement card;
    const std::wstring tag{winrt::to_hstring(content.tag)};

    Grid grid;
    grid.ColumnSpacing(10);
    grid.RowSpacing(8);
    for (const auto width : {GridLengthHelper::Auto(), GridLengthHelper::FromValueAndType(1, GridUnitType::Star),
                             GridLengthHelper::Auto()}) {
        ColumnDefinition column;
        column.Width(width);
        grid.ColumnDefinitions().Append(column);
    }
    for (int i = 0; i < 2; ++i) {
        RowDefinition row;
        row.Height(GridLengthHelper::Auto());
        grid.RowDefinitions().Append(row);
    }

    const Look kind = look(content.kind);
    const auto icon = makeIcon(kind.icon, 20);
    icon.Foreground(ui::brush(theme, kind.brush));
    icon.VerticalAlignment(VerticalAlignment::Top);
    icon.Margin({0, 2, 0, 0});
    place(grid, icon, 0, 0);

    card.title = ui::text(content.title, L"SkTextStrong");
    card.title.VerticalAlignment(VerticalAlignment::Center);
    Automation::AutomationProperties::SetName(card.title, hstring{spokenTitle(content)});
    identify(card.title, L"CardTitle-" + tag);
    place(grid, card.title, 0, 1, content.holds ? 2 : 1);

    // Крестик добавляется раньше тела: порядок Tab идёт сверху вниз. У карточки с holds его нет.
    if (!content.holds) {
        Button close;
        close.Style(ui::style(L"SkIconButton"));
        close.Content(makeIcon(Icon::Close, 16));
        close.Margin({0, -8, -8, 0});
        close.VerticalAlignment(VerticalAlignment::Top);
        ui::describeElement(close, L"Закрыть");
        identify(close, L"CardClose-" + tag);
        close.Click([run = events.close](auto&&, auto&&) { run(); });
        place(grid, close, 0, 2);
        card.first = close;
        card.close = close;
    }

    const bool hasPicture = !content.picture.empty();
    const bool beside = hasPicture && std::max(content.picture.size.w, content.picture.size.h) <= 128;
    StackPanel body;
    body.Spacing(8);
    if (hasPicture && !beside) body.Children().Append(picture(content, false));
    if (!content.text.empty()) body.Children().Append(message(content, events.selecting));

    const std::size_t count = std::min(content.actions.size(), kMaxActions);
    if (count > 0) {
        const auto actions = makeWrapPanel(8);
        for (std::size_t i = 0; i < count; ++i) {
            const CardAction& action = content.actions[i];
            auto button = ui::textButton(action.icon, action.title, action.primary ? L"SkAccentButton" : L"SkTextButton",
                                         [run = events.action, i] { run(i); });
            ui::describeElement(button, action.title);
            identify(button, L"CardAction-" + tag + L"-" + std::to_wstring(i));
            actions.Children().Append(button);
            if (i == 0 || i == content.focus) card.first = button;
        }
        body.Children().Append(actions);
    }

    if (beside) place(grid, picture(content, true), 1, 0);
    place(grid, body, 1, 1, 2);

    card.root = Border();
    card.root.Padding({14, 14, 14, 14});
    card.root.CornerRadius({18, 18, 18, 18});
    card.root.BorderThickness({1, 1, 1, 1});
    card.root.BorderBrush(ui::brush(theme, L"SkSurfaceStrokeBrush"));
    card.root.Background(ui::brush(theme, L"SkSurfaceBrush"));
    card.root.Child(grid);
    return card;
}

}  // namespace sk::card
