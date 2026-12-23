#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "../controls/ui_kit.h"

// Строители строк настроек: «название и пояснение — элемент». Значения читаются обратно без
// перестройки, поэтому фокус не теряется.
namespace sk::prefs {

namespace mux = winrt::Microsoft::UI::Xaml;

struct Label {
    std::wstring_view title;
    std::wstring_view id;        // AutomationId, латиницей
    std::wstring_view hint{};
    std::optional<Icon> icon{};
};

struct Choice {
    std::wstring_view title;
    std::wstring_view id;
    std::optional<Icon> icon{};
};

struct Range {
    double min = 0;
    double max = 100;
    double step = 1;
    std::wstring_view unit{};
};

void setId(mux::DependencyObject const& element, std::wstring_view id);
void setVisible(mux::UIElement const& element, bool visible);
mux::Controls::StackPanel column(double spacing = 4);
mux::Controls::StackPanel line(double spacing = 8);
// Кнопка «значок и подпись» стиля SkTextButton с идентификатором.
mux::Controls::Button action(Icon icon, std::wstring_view title, std::wstring_view id, std::function<void()> run);
// Значок предупреждения и текст: состояние не только цветом.
struct Warning {
    mux::Controls::StackPanel root{nullptr};
    mux::Controls::TextBlock text{nullptr};
    void show(std::wstring_view message);   // пустая строка прячет
};

class Form {
public:
    explicit Form(mux::Controls::StackPanel host) : host_(std::move(host)) {}
    mux::Controls::StackPanel const& host() const { return host_; }

    void add(mux::UIElement const& element) { host_.Children().Append(element); }
    void heading(std::wstring_view title);
    mux::Controls::TextBlock note(std::wstring_view text, std::wstring_view style = L"SkCaption");
    Warning warning();
    // stacked — элемент под подписью, а не справа: для широких наборов.
    mux::Controls::Grid row(const Label& label, mux::FrameworkElement const& control, bool stacked = false);

    mux::Controls::ToggleSwitch toggle(const Label& label, std::function<bool()> get, std::function<void(bool)> set);
    mux::Controls::ComboBox combo(const Label& label, const std::vector<std::wstring>& options,
                                  std::function<int()> get, std::function<void(int)> set);
    mux::Controls::Slider slider(const Label& label, const Range& range, std::function<double()> get,
                                 std::function<void(double)> set);
    mux::Controls::NumberBox number(const Label& label, const Range& range, std::function<int()> get,
                                    std::function<void(int)> set);
    void segments(const Label& label, const std::vector<Choice>& choices, std::function<int()> get,
                  std::function<void(int)> set);

    void watch(std::function<void()> sync);  // выполняется сразу и при каждом refresh()
    void refresh();
    static bool refreshing();                // изменение пришло из программы, а не от пользователя
    static void quietly(const std::function<void()>& change);

private:
    mux::Controls::StackPanel host_;
    std::vector<std::function<void()>> watchers_;
};

}  // namespace sk::prefs
