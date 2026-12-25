#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "../controls/ui_kit.h"
#include "settings_cards.h"

// Строители строк настроек: «название и пояснение — элемент», строки собраны в карточки. Значения читаются
// обратно без перестройки, поэтому фокус не теряется.
namespace sk::prefs {

namespace mux = winrt::Microsoft::UI::Xaml;

struct Label {
    std::wstring_view title;
    std::wstring_view id;        // AutomationId, латиницей
    std::wstring_view hint{};
    std::optional<Icon> icon{};
    std::wstring_view spoken{};  // имя для диктора и UI Automation, когда подпись короче смысла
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

    void add(mux::UIElement const& element) { put(element, Slot::Block); }    // отдельный блок карточки
    void join(mux::UIElement const& element) { put(element, Slot::Joined); }  // продолжение строки над ним
    mux::UIElement last() const { return last_; }                             // добавленное последним
    void heading(std::wstring_view title);                                    // начинает новую карточку
    void footer(std::wstring_view text);                                      // подпись под карточкой
    mux::Controls::TextBlock note(std::wstring_view text, std::wstring_view style = L"SkCaption");
    Warning warning();
    // Элемент стоит справа, если помещается, иначе под подписью; stacked — всегда под ней.
    // Пустой label.id: имена и идентификаторы элементам задаёт вызывающий.
    mux::Controls::Grid row(const Label& label, mux::FrameworkElement const& control, bool stacked = false);
    void switchRow(const Label& label, mux::Controls::ToggleSwitch const& box);

    mux::Controls::ToggleSwitch toggle(const Label& label, std::function<bool()> get, std::function<void(bool)> set);
    // Список и поле числа без своей строки: для строк из нескольких элементов.
    mux::Controls::ComboBox choice(const std::vector<std::wstring>& options, std::function<int()> get,
                                   std::function<void(int)> set);
    mux::Controls::NumberBox spin(const Range& range, std::function<int()> get, std::function<void(int)> set);
    mux::Controls::ComboBox combo(const Label& label, const std::vector<std::wstring>& options,
                                  std::function<int()> get, std::function<void(int)> set);
    mux::Controls::Slider slider(const Label& label, const Range& range, std::function<double()> get,
                                 std::function<void(double)> set);
    void segments(const Label& label, const std::vector<Choice>& choices, std::function<int()> get,
                  std::function<void(int)> set);

    void watch(std::function<void()> sync);  // выполняется сразу и при каждом refresh()
    void refresh();
    static bool refreshing();                // изменение пришло из программы, а не от пользователя
    static void quietly(const std::function<void()>& change);

private:
    mux::Controls::Border put(mux::UIElement const& element, Slot kind);

    mux::Controls::StackPanel host_;
    mux::Controls::Border card_{nullptr};  // открытая карточка
    mux::UIElement last_{nullptr};
    std::vector<std::function<void()>> watchers_;
};

}  // namespace sk::prefs
