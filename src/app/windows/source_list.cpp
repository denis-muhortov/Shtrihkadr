#include "pch.h"
#include "source_list.h"

#include <algorithm>
#include <memory>

#include "../../engine/capture/frame_source.h"
#include "../../engine/platform/monitors.h"
#include "../model/app_controller.h"
#include "../model/messages.h"

namespace sk::picker {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using winrt::hstring;
using winrt::Windows::System::VirtualKey;

constexpr SizeI kThumbnail{160, 100};

bool contains(const std::wstring& text, const std::wstring& query) {
    if (query.empty()) return true;
    return FindStringOrdinal(FIND_FROMSTART, text.c_str(), static_cast<int>(text.size()), query.c_str(),
                             static_cast<int>(query.size()), TRUE) >= 0;
}

}  // namespace

SourceList::SourceList(Controls::StackPanel list, FrameworkElement theme)
    : list_(std::move(list)), theme_(std::move(theme)) {}

void SourceList::clear() {
    ++generation_;
    rows_.clear();
    groups_.clear();
    query_.clear();
    list_.Children().Clear();
}

void SourceList::report(std::wstring_view message) {
    if (updated) updated(message);
}

void SourceList::showMonitors() {
    clear();
    for (const auto& monitor : enumerateMonitors()) {
        const std::wstring number = std::to_wstring(monitor.number);
        RowSpec spec;
        spec.target = CaptureTarget::monitor(monitor.device);
        spec.badge = number;
        spec.icon = Icon::Monitor;
        spec.title = L"Экран " + number;
        spec.details = sizeText(monitor.bounds.size()) + (monitor.primary ? L" · Основной" : L"");
        spec.id = L"SourceMonitor" + number;
        append(spec);
    }
    mark(selected_);
    report(rows_.empty() ? L"Экраны не найдены." : L"");
    loadThumbnail(0, generation_);
}

void SourceList::showWindows(bool forShot) {
    clear();
    report(L"Ищем окна…");
    const auto found = std::make_shared<std::vector<WindowInfo>>();
    app().background([found] { *found = enumerateWindows(); },
                     life_.wrap([this, found, forShot, generation = generation_] {
                         if (generation != generation_) return;
                         fill(*found, forShot);
                     }));
}

void SourceList::fill(const std::vector<WindowInfo>& windows, bool forShot) {
    // Группы идут в порядке первого окна программы на экране.
    std::vector<std::pair<std::wstring, std::vector<const WindowInfo*>>> programs;
    for (const auto& window : windows) {
        const std::wstring& key = window.exePath.empty() ? window.app : window.exePath;
        auto it = std::find_if(programs.begin(), programs.end(), [&](const auto& p) { return p.first == key; });
        if (it == programs.end()) it = programs.insert(programs.end(), {key, {}});
        it->second.push_back(&window);
    }
    int number = 0;
    for (const auto& [key, group] : programs) {
        const std::wstring& program = group.front()->app;
        const bool single = group.size() == 1;
        Group entry;
        entry.first = rows_.size();
        entry.count = group.size();
        if (!single) {
            entry.header = ui::text(program, L"SkCaption");
            entry.header.Margin({8, 6, 8, 0});
            Automation::AutomationProperties::SetHeadingLevel(entry.header,
                                                              Automation::Peers::AutomationHeadingLevel::Level2);
            list_.Children().Append(entry.header);
        }
        for (const WindowInfo* window : group) {
            RowSpec spec;
            spec.target = CaptureTarget::ofWindow(window->handle);
            spec.title = window->title.empty() ? program : window->title;
            if (single) spec.details = program;
            if (window->minimized) spec.details += spec.details.empty() ? L"Свёрнуто" : L" · Свёрнуто";
            spec.id = L"SourceWindow" + std::to_wstring(number++);
            spec.search = program + L" " + window->title;
            spec.enabled = !(forShot && window->minimized);
            spec.thumbnail = !window->minimized;
            append(spec);
        }
        groups_.push_back(std::move(entry));
    }
    mark(selected_);
    if (!query_.empty()) filter(query_);
    else report(rows_.empty() ? L"Подходящих окон нет. Откройте нужное окно и обновите список." : L"");
    loadThumbnail(0, generation_);
}

void SourceList::append(const RowSpec& spec) {
    SourceRow row = makeRow(spec, theme_);
    const std::size_t index = rows_.size();
    row.button.Click(life_.wrap([this, index, generation = generation_](auto&&, auto&&) {
        if (generation != generation_ || index >= rows_.size() || !chosen) return;
        const CaptureTarget target = rows_[index].target;  // выбор может перестроить список
        chosen(target);
    }));
    row.button.KeyDown(life_.wrap([this, index](auto&&, Input::KeyRoutedEventArgs const& args) {
        const int all = static_cast<int>(rows_.size());
        switch (args.Key()) {
        case VirtualKey::Up: move(index, -1); break;
        case VirtualKey::Down: move(index, 1); break;
        case VirtualKey::Home: move(index, -all); break;
        case VirtualKey::End: move(index, all); break;
        default: return;
        }
        args.Handled(true);
    }));
    list_.Children().Append(row.button);
    rows_.push_back(std::move(row));
}

bool SourceList::usable(std::size_t index) const {
    const auto& button = rows_[index].button;
    return button.IsEnabled() && button.Visibility() == Visibility::Visible;
}

// Шаг ±1 — соседняя строка; шаг на весь список — крайняя.
bool SourceList::move(std::size_t from, int step) {
    const int count = static_cast<int>(rows_.size());
    const int direction = step < 0 ? -1 : 1;
    int target = -1;
    for (int i = static_cast<int>(from) + direction; i >= 0 && i < count; i += direction) {
        if (!usable(static_cast<std::size_t>(i))) continue;
        target = i;
        if (std::abs(step) == 1) break;
    }
    if (target < 0) return false;
    return rows_[static_cast<std::size_t>(target)].button.Focus(FocusState::Keyboard);
}

bool SourceList::focus() {
    std::optional<std::size_t> first;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (!usable(i)) continue;
        if (!first) first = i;
        if (selected_ && rows_[i].target == *selected_) {
            first = i;
            break;
        }
    }
    return first && rows_[*first].button.Focus(FocusState::Programmatic);
}

void SourceList::mark(const std::optional<CaptureTarget>& selected) {
    selected_ = selected;
    for (const auto& row : rows_) markRow(row, selected_ && row.target == *selected_, theme_);
}

void SourceList::filter(std::wstring query) {
    query_ = std::move(query);
    bool any = false;
    for (const auto& group : groups_) {
        bool shown = false;
        for (std::size_t i = group.first; i < group.first + group.count && i < rows_.size(); ++i) {
            const bool match = contains(rows_[i].search, query_);
            rows_[i].button.Visibility(match ? Visibility::Visible : Visibility::Collapsed);
            shown = shown || match;
        }
        if (group.header) group.header.Visibility(shown ? Visibility::Visible : Visibility::Collapsed);
        any = any || shown;
    }
    // Пока окна ещё не перечислены, пояснение о поиске не должно сменяться на «не найдено».
    if (!groups_.empty()) report(any ? L"" : L"Ничего не найдено.");
}

void SourceList::loadThumbnail(std::size_t index, unsigned generation) {
    while (index < rows_.size() && !rows_[index].thumbnail) ++index;
    if (index >= rows_.size()) return;
    const auto image = std::make_shared<Image>();
    app().background(
        [image, target = rows_[index].target] {
            if (auto shot = captureThumbnail(target, kThumbnail)) *image = std::move(*shot);
        },
        life_.wrap([this, image, index, generation] {
            if (generation != generation_) return;
            if (!image->empty()) {
                rows_[index].picture.Source(ui::toBitmap(*image));
                rows_[index].placeholder.Visibility(Visibility::Collapsed);
            }
            loadThumbnail(index + 1, generation);  // по одной: очередь фоновых задач общая
        }));
}

}  // namespace sk::picker
