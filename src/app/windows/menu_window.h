#pragma once
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../model/app_controller.h"
#include "../shell/floating_window.h"
#include "../shell/standard_window.h"
#include "panel_lifetime.h"

namespace sk {

namespace ui { class TouchLink; }

// Строка меню. Toggle, Choice и Group меню не закрывают: можно отметить несколько пунктов подряд.
struct MenuRow {
    enum class Kind : std::uint8_t { Action, Toggle, Choice, Group, Separator, Element };
    Kind kind = Kind::Action;
    Icon icon = Icon::More;
    std::wstring title;
    std::wstring id;                   // AutomationId
    std::wstring keys;                 // сочетание клавиш справа
    std::function<void()> run;
    std::function<bool()> checked;     // Toggle и Choice; перечитывается после каждого изменения состояния
    bool enabled = true;
    std::vector<MenuRow> rows;         // Group: раскрываются на месте
    winrt::Microsoft::UI::Xaml::UIElement element{nullptr};  // Element: ползунок и подобное
};

// Меню панели в собственном окне. Меню WinUI закрывалось после каждой отметки, забирало себе первый щелчок мимо
// и оставляло Windows по два объекта с каждого показа. Это окно одно, а щелчок по панели сразу доходит до кнопки.
class MenuWindow {
public:
    MenuWindow();
    ~MenuWindow();
    MenuWindow(const MenuWindow&) = delete;
    MenuWindow& operator=(const MenuWindow&) = delete;

    // owner — окно панели с кнопкой anchor: меню встаёт рядом с ней.
    void open(PanelPopup kind, std::wstring_view name, const std::vector<MenuRow>& rows,
              winrt::Microsoft::UI::Xaml::FrameworkElement const& anchor, HWND owner);
    // Ввод возвращается туда, где был до меню. toPanel — остаётся у панели: команда сейчас откроет своё окно.
    void close(bool toPanel = false);
    bool visible() const { return host_->visible(); }

private:
    using ToggleButton = winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton;
    struct Mark {
        ToggleButton button{nullptr};
        winrt::Microsoft::UI::Xaml::UIElement sign{nullptr};  // галочка: выбор виден и без цвета
        std::function<bool()> checked;
    };

    void fill(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& list, const std::vector<MenuRow>& rows);
    winrt::Microsoft::UI::Xaml::Controls::Control makeRow(const MenuRow& row);
    void addGroup(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& list, const MenuRow& row);
    void refresh();
    void focusFirst();
    void step(int by);
    bool arrow(winrt::Windows::System::VirtualKey key);
    void paint();
    void relayout();
    void changed(AppChange change);

    winrt::Microsoft::UI::Xaml::Window window_;
    winrt::Microsoft::UI::Xaml::Controls::Grid root_;
    winrt::Microsoft::UI::Xaml::Controls::Border card_;
    winrt::Microsoft::UI::Xaml::Controls::ScrollViewer scroller_;
    winrt::Microsoft::UI::Xaml::Controls::StackPanel list_;
    std::unique_ptr<FloatingWindow> host_;
    std::unique_ptr<ThemeLink> theme_;
    std::unique_ptr<ui::TouchLink> touch_;
    std::vector<winrt::Microsoft::UI::Xaml::Controls::Control> stops_;  // остановки клавиатуры сверху вниз
    std::vector<Mark> marks_;
    winrt::weak_ref<winrt::Microsoft::UI::Xaml::FrameworkElement> anchor_;
    HWND owner_ = nullptr;
    HWND before_ = nullptr;  // чьё окно было активным до меню
    PanelPopup kind_ = PanelPopup::None;
    PanelMode mode_ = PanelMode::Ready;
    bool keyboard_ = false;   // меню открыли клавишами
    bool wantFocus_ = false;  // до загрузки строк фокус не ставится
    int token_ = 0;
    Lifetime life_;
};

}  // namespace sk
