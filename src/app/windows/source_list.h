#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "../../engine/platform/window_list.h"
#include "panel_lifetime.h"
#include "source_rows.h"

namespace sk::picker {

// Список экранов или окон: строки, миниатюры по одной в фоне, поиск и ход стрелками.
class SourceList {
public:
    SourceList(winrt::Microsoft::UI::Xaml::Controls::StackPanel list,
               winrt::Microsoft::UI::Xaml::FrameworkElement theme);
    SourceList(const SourceList&) = delete;
    SourceList& operator=(const SourceList&) = delete;

    std::function<void(const CaptureTarget&)> chosen;
    // Список изменился: message — пояснение вместо строк или пусто.
    std::function<void(std::wstring_view message)> updated;

    void showMonitors();
    void showWindows(bool forShot);  // свёрнутое окно для снимка недоступно
    void filter(std::wstring query);
    void mark(const std::optional<CaptureTarget>& selected);
    void clear();                    // результаты незавершённых загрузок отбрасываются
    bool focus();                    // выбранная строка, иначе первая доступная

private:
    struct Group {
        winrt::Microsoft::UI::Xaml::Controls::TextBlock header{nullptr};
        std::size_t first = 0, count = 0;
    };

    void fill(const std::vector<WindowInfo>& windows, bool forShot);
    void append(const RowSpec& spec);
    void loadThumbnail(std::size_t index, unsigned generation);
    bool move(std::size_t from, int step);  // к соседней видимой доступной строке
    bool usable(std::size_t index) const;
    void report(std::wstring_view message);

    winrt::Microsoft::UI::Xaml::Controls::StackPanel list_;
    winrt::Microsoft::UI::Xaml::FrameworkElement theme_;
    std::vector<SourceRow> rows_;
    std::vector<Group> groups_;
    std::optional<CaptureTarget> selected_;
    std::wstring query_;
    unsigned generation_ = 0;
    Lifetime life_;
};

}  // namespace sk::picker
