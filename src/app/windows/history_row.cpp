#include "pch.h"
#include "history_row.h"

#include <cwchar>
#include <filesystem>

#include "../../core/base/text.h"
#include "../../core/base/time.h"
#include "../model/app_controller.h"
#include "../model/messages.h"
#include "../shell/dialogs.h"
#include "help_common.h"

namespace sk::recent {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using winrt::Windows::System::VirtualKey;

std::wstring dateText(std::int64_t unixSeconds) {
    ULARGE_INTEGER ticks{};
    ticks.QuadPart = static_cast<std::uint64_t>(unixSeconds + 11'644'473'600LL) * 10'000'000ULL;
    const FILETIME file{ticks.LowPart, ticks.HighPart};
    SYSTEMTIME utc{}, local{};
    if (!FileTimeToSystemTime(&file, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) return {};
    wchar_t text[32]{};
    std::swprintf(text, std::size(text), L"%02d.%02d.%04d, %02d:%02d", int{local.wDay}, int{local.wMonth},
                  int{local.wYear}, int{local.wHour}, int{local.wMinute});
    return text;
}

std::wstring detailsText(const HistoryItem& item) {
    std::wstring text = dateText(item.createdUnix);
    if (item.kind == MediaKind::Video) text += L" · " + durationText(item.durationMs * kTicksPerMs);
    text += L" · " + bytesText(item.bytes);
    if (item.width > 0 && item.height > 0) text += L" · " + sizeText({item.width, item.height});
    return text;
}

// Значок без подписи: подсказка называет действие, диктор слышит ещё и имя файла.
Button iconButton(Icon icon, std::wstring_view title, std::wstring_view id, const std::wstring& file,
                  std::function<void()> run) {
    Button button;
    button.Style(ui::style(L"SkIconButton"));
    button.Content(makeIcon(icon, 20));
    ui::describeElement(button, title);
    Automation::AutomationProperties::SetName(button, winrt::hstring{std::wstring(title) + L": " + file});
    Automation::AutomationProperties::SetAutomationId(button, winrt::hstring{id});
    if (run) button.Click([run = std::move(run)](auto&&, auto&&) { run(); });
    return button;
}

StackPanel strip(double spacing) {
    StackPanel panel;
    panel.Orientation(Orientation::Horizontal);
    panel.Spacing(spacing);
    panel.VerticalAlignment(VerticalAlignment::Center);
    return panel;
}

void display(UIElement const& element, bool visible) {
    element.Visibility(visible ? Visibility::Visible : Visibility::Collapsed);
}

ColumnDefinition columnOf(GridUnitType unit) {
    ColumnDefinition part;
    part.Width({1, unit});
    return part;
}

}  // namespace

HistoryRow::HistoryRow(HistoryItem item, RowContext context) : item_(std::move(item)), context_(std::move(context)) {
    name_ = pathFromUtf8(item_.path).filename().wstring();
}

std::shared_ptr<HistoryRow> HistoryRow::create(const HistoryItem& item, const RowContext& context) {
    std::shared_ptr<HistoryRow> row(new HistoryRow(item, context));
    row->build();
    return row;
}

void HistoryRow::build() {
    card_ = Border();
    card_.CornerRadius({12, 12, 12, 12});
    card_.BorderThickness({1, 1, 1, 1});
    card_.Padding({10, 10, 10, 10});
    Automation::AutomationProperties::SetName(card_, winrt::hstring{name_});

    Grid grid;
    grid.ColumnSpacing(12);
    grid.ColumnDefinitions().Append(columnOf(GridUnitType::Auto));
    grid.ColumnDefinitions().Append(columnOf(GridUnitType::Star));
    grid.ColumnDefinitions().Append(columnOf(GridUnitType::Auto));
    grid.Children().Append(buildPicture());
    const auto info = buildInfo();
    Grid::SetColumn(info, 1);
    grid.Children().Append(info);
    buildActions();
    Grid::SetColumn(actions_, 2);
    Grid::SetColumn(recovery_, 2);
    grid.Children().Append(actions_);
    grid.Children().Append(recovery_);
    card_.Child(grid);
    paint();
}

void HistoryRow::paint() {
    card_.Background(ui::brush(context_.root, L"SkSurfaceBrush"));
    card_.BorderBrush(ui::brush(context_.root, L"SkDividerBrush"));
    frame_.Background(ui::brush(context_.root, L"SkControlBrush"));
}

Grid HistoryRow::buildPicture() {
    frame_ = Grid();
    frame_.Width(96);
    frame_.Height(56);
    frame_.CornerRadius({8, 8, 8, 8});
    const auto kind = makeIcon(item_.kind == MediaKind::Video ? Icon::FileVideo : Icon::FileImage, 24);
    kind.HorizontalAlignment(HorizontalAlignment::Center);
    kind.VerticalAlignment(VerticalAlignment::Center);
    frame_.Children().Append(kind);
    picture_ = Controls::Image();
    picture_.Stretch(Media::Stretch::Uniform);
    Automation::AutomationProperties::SetAccessibilityView(picture_, Automation::Peers::AccessibilityView::Raw);
    frame_.Children().Append(picture_);
    return frame_;
}

StackPanel HistoryRow::buildInfo() {
    StackPanel info;
    info.Spacing(2);
    info.VerticalAlignment(VerticalAlignment::Center);
    title_ = ui::text(name_, L"SkTextStrong");
    title_.TextWrapping(TextWrapping::NoWrap);
    title_.TextTrimming(TextTrimming::CharacterEllipsis);
    ui::setTip(title_, pathFromUtf8(item_.path).wstring(), true);
    info.Children().Append(title_);

    editor_ = Grid();
    editor_.ColumnSpacing(4);
    editor_.ColumnDefinitions().Append(columnOf(GridUnitType::Star));
    editor_.ColumnDefinitions().Append(columnOf(GridUnitType::Auto));
    editor_.ColumnDefinitions().Append(columnOf(GridUnitType::Auto));
    input_ = TextBox();
    input_.MinHeight(36);
    Automation::AutomationProperties::SetName(input_, L"Новое имя файла без расширения");
    Automation::AutomationProperties::SetAutomationId(input_, L"HistoryRenameInput");
    editor_.Children().Append(input_);
    const auto weak = weak_from_this();
    const auto save = iconButton(Icon::Check, L"Сохранить имя", L"HistoryRenameSave", name_, [weak] {
        if (const auto self = weak.lock()) self->commitRename();
    });
    const auto cancel = iconButton(Icon::Close, L"Отменить переименование", L"HistoryRenameCancel", name_, [weak] {
        const auto self = weak.lock();
        if (!self) return;
        self->endRename();
        self->more_.Focus(FocusState::Programmatic);
    });
    Grid::SetColumn(save, 1);
    Grid::SetColumn(cancel, 2);
    editor_.Children().Append(save);
    editor_.Children().Append(cancel);
    input_.KeyDown([weak](auto&&, Input::KeyRoutedEventArgs const& e) {
        const auto self = weak.lock();
        if (!self) return;
        if (e.Key() != VirtualKey::Enter) return;
        e.Handled(true);
        self->commitRename();
    });
    // Esc отменяет и с кнопок рядом с полем.
    editor_.KeyDown([weak](auto&&, Input::KeyRoutedEventArgs const& e) {
        const auto self = weak.lock();
        if (!self || e.Key() != VirtualKey::Escape) return;
        e.Handled(true);
        self->endRename();
        self->more_.Focus(FocusState::Keyboard);
    });
    display(editor_, false);
    info.Children().Append(editor_);

    problem_ = ui::text(L"", L"SkCaption");
    display(problem_, false);
    info.Children().Append(problem_);
    details_ = ui::text(detailsText(item_), L"SkCaption");
    info.Children().Append(details_);

    lost_ = strip(6);
    lost_.Children().Append(makeIcon(Icon::Warning, 16));
    lost_.Children().Append(ui::text(L"Файл перемещён", L"SkTextStrong"));
    display(lost_, false);
    info.Children().Append(lost_);
    return info;
}

void HistoryRow::buildActions() {
    const std::string path = item_.path;
    actions_ = strip(4);
    open_ = iconButton(Icon::Play, L"Открыть", L"HistoryOpen", name_, [path] { app().openFile(path); });
    actions_.Children().Append(open_);
    actions_.Children().Append(
        iconButton(Icon::Copy, L"Копировать файл", L"HistoryCopy", name_, [path] { app().copyFile(path); }));
    actions_.Children().Append(iconButton(Icon::FolderOpen, L"Показать в папке", L"HistoryReveal", name_,
                                          [path] { app().revealFile(path); }));
    more_ = iconButton(Icon::More, L"Ещё действия", L"HistoryMore", name_, [weak = weak_from_this()] {
        if (const auto self = weak.lock()) self->openMore();
    });
    actions_.Children().Append(more_);

    recovery_ = strip(8);
    const auto weak = weak_from_this();
    find_ = ui::textButton(Icon::Search, L"Найти", L"SkTextButton", [weak] {
        if (const auto self = weak.lock()) self->find();
    });
    ui::describeElement(find_, L"Найти");
    Automation::AutomationProperties::SetAutomationId(find_, L"HistoryFind");
    Automation::AutomationProperties::SetName(find_, winrt::hstring{L"Найти: " + name_});
    const auto forget = ui::textButton(Icon::EyeOff, L"Убрать", L"SkTextButton", [path] { app().forgetFile(path); });
    ui::describeElement(forget, L"Убрать из списка");
    Automation::AutomationProperties::SetAutomationId(forget, L"HistoryForget");
    Automation::AutomationProperties::SetName(forget, winrt::hstring{L"Убрать из списка: " + name_});
    recovery_.Children().Append(find_);
    recovery_.Children().Append(forget);
    display(recovery_, false);
}

void HistoryRow::openMore() {
    if (ui::closedNow(more_)) return;
    const auto menu = ui::makeMenu(more_, L"HistoryMore");
    const auto weak = weak_from_this();
    const std::string path = item_.path;
    const auto add = [&menu](Icon icon, std::wstring_view title, std::wstring_view id, std::function<void()> run) {
        // После закрытия меню: иначе оно вернёт фокус себе поверх поля или диалога.
        auto item = ui::menuItem(icon, title, [run = std::move(run)] { app().post(run); });
        Automation::AutomationProperties::SetAutomationId(item, winrt::hstring{id});
        menu.Items().Append(item);
    };
    add(Icon::Rename, L"Переименовать", L"HistoryRename", [weak] {
        if (const auto self = weak.lock()) self->startRename();
    });
    if (item_.kind == MediaKind::Shot)
        add(Icon::Pen, L"Разметить копию", L"HistoryEditCopy", [path] { app().editCopy(path); });
    add(Icon::EyeOff, L"Убрать из списка", L"HistoryRemove", [path] { app().forgetFile(path); });
    menu.Items().Append(ui::menuSeparator());
    add(Icon::Trash, L"В корзину", L"HistoryTrash", [root = context_.root, name = name_, path] {
        help::confirm(root, L"Переместить в корзину?", name, L"В корзину", [path] { app().recycleFile(path); });
    });
    menu.ShowAt(more_);
}

void HistoryRow::update(const HistoryItem& item) {
    if (item == item_) return;
    item_ = item;
    details_.Text(winrt::hstring{detailsText(item_)});
}

void HistoryRow::setMissing(bool missing) {
    if (missing == missing_) return;
    const bool focused = hasFocus();
    if (missing) endRename();
    missing_ = missing;
    display(actions_, !missing);
    display(recovery_, missing);
    display(lost_, missing);
    if (!focused) return;
    card_.UpdateLayout();  // скрытая до сих пор кнопка ещё не принимает фокус
    focus();
}

void HistoryRow::setPicture(Media::ImageSource const& picture) { picture_.Source(picture); }

bool HistoryRow::hasFocus() const {
    const auto xaml = context_.root.XamlRoot();
    if (!xaml) return false;
    auto node = Input::FocusManager::GetFocusedElement(xaml).try_as<DependencyObject>();
    while (node) {
        if (node == card_) return true;
        node = Media::VisualTreeHelper::GetParent(node);
    }
    return false;
}

void HistoryRow::focus() {
    if (missing_) find_.Focus(FocusState::Programmatic);
    else if (editor_.Visibility() == Visibility::Visible) input_.Focus(FocusState::Programmatic);
    else open_.Focus(FocusState::Programmatic);
}

void HistoryRow::find() {
    const auto self = shared_from_this();  // список перестраивается прямо во время вызова
    const FilePick kind = item_.kind == MediaKind::Video ? FilePick::Video : FilePick::Shot;
    if (const auto found = pickFile(context_.window, kind, pathFromUtf8(item_.path).parent_path()))
        app().locateFile(item_.path, *found);
}

void HistoryRow::startRename() {
    if (missing_) return;
    input_.Text(winrt::hstring{pathFromUtf8(item_.path).stem().wstring()});
    display(title_, false);
    display(problem_, false);
    display(actions_, false);
    display(editor_, true);
    editor_.UpdateLayout();
    input_.Focus(FocusState::Keyboard);
    input_.SelectAll();
}

void HistoryRow::commitRename() {
    const auto self = shared_from_this();  // новое имя заменяет эту карточку другой
    const std::wstring stem{input_.Text()};
    const bool same = stem == pathFromUtf8(item_.path).stem().wstring();
    const std::wstring error = app().renameFile(item_.path, stem);
    if (!error.empty()) {
        problem_.Text(winrt::hstring{error + L"."});
        display(problem_, true);
        ui::announce(problem_, error, true);
        input_.Focus(FocusState::Keyboard);
        return;
    }
    if (!same) return;  // карточку с новым именем построил список, фокус уже на ней
    endRename();
    more_.Focus(FocusState::Programmatic);
}

void HistoryRow::endRename() {
    if (editor_.Visibility() != Visibility::Visible) return;
    display(editor_, false);
    display(problem_, false);
    display(title_, true);
    display(actions_, !missing_);
    card_.UpdateLayout();
}

}  // namespace sk::recent
