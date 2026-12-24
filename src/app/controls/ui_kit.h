#pragma once
#include <functional>
#include <string>
#include <vector>

#include "../../core/video/image.h"
#include "../model/app_types.h"
#include "SkIcon.h"

// Общие приёмы интерфейса: подписи и подсказки команд, меню, объявления диктору, появление окон.
// Срезы берут их отсюда, чтобы панель, палитра, меню и настройки выглядели и звучали одинаково.
namespace sk::ui {

namespace mux = winrt::Microsoft::UI::Xaml;

// Название действия для подсказки, экранного диктора и UI Automation. Сочетание дописывается в подсказку.
void describeElement(mux::Controls::Control const& control, std::wstring_view title, std::wstring_view keys = {});
// Подсказка, доступное имя, значок и доступность кнопки из describe(). Вызывать при каждом AppChange.
void refreshCommand(mux::Controls::Primitives::ButtonBase const& button, Command command, double iconSize = 20);
// Один раз: щелчок выполняет команду. AutomationId — для автотестов интерфейса, латиницей.
void bindCommand(mux::Controls::Primitives::ButtonBase const& button, Command command, std::wstring_view automationId);

// Сочетание команды для подсказки, «» если отключено или занято.
std::wstring hotkeyOf(Command command);

// Подсказка при наведении и фокусе клавиатуры; пустая строка убирает. ToolTipService не использовать: см. ui_tip.cpp.
// describe: текст говорит больше, чем имя элемента, и нужен экранному диктору.
void setTip(mux::FrameworkElement const& element, std::wstring_view value, bool describe = false);

// Пустое меню окна, в котором стоит anchor: одно на вид (kind), его надо заполнить и показать. Раскрывается отдельным
// окном и не обрезается панелью. Обработчики самого меню не копить: оно то же самое при следующем вызове.
// nested получает прежние вложенные меню для nestedMenu: они тоже раскрываются окнами и служат повторно.
mux::Controls::MenuFlyout makeMenu(mux::FrameworkElement const& anchor, std::wstring_view kind,
                                   std::vector<mux::Controls::MenuFlyoutSubItem>* nested = nullptr);
mux::Controls::MenuFlyoutSubItem nestedMenu(const std::vector<mux::Controls::MenuFlyoutSubItem>& nested, Icon icon,
                                            std::wstring_view title, std::wstring_view automationId);
mux::Controls::Flyout makeFlyout(mux::FrameworkElement const& anchor, std::wstring_view kind,
                                 mux::UIElement const& content);
// Пункт меню со значком, подписью и сочетанием.
mux::Controls::MenuFlyoutItem menuItem(Command command);
mux::Controls::MenuFlyoutItem menuItem(Icon icon, std::wstring_view title, std::function<void()> run,
                                       bool enabled = true);
mux::Controls::ToggleMenuFlyoutItem menuToggle(Icon icon, std::wstring_view title, bool on,
                                               std::function<void()> run);
mux::Controls::MenuFlyoutSeparator menuSeparator();

// Кнопка «значок + подпись» с готовым стилем: L"SkTextButton", L"SkAccentButton", L"SkRecordButton"…
mux::Controls::Button textButton(Icon icon, std::wstring_view title, std::wstring_view style,
                                 std::function<void()> run);
mux::Controls::StackPanel iconLabel(Icon icon, std::wstring_view title, double iconSize = 20);
mux::Controls::TextBlock text(std::wstring_view value, std::wstring_view style = L"SkText");

mux::Style style(std::wstring_view key);
// Зона нажатия из раздела 13: 36 × 36 задана стилями, в сенсорном режиме — 44 × 44. Подгоняет всё, что разметка
// и код окна положили под root; вне сенсорного режима вид не меняется. Вызывать перед измерением по содержимому.
void applyTouch(mux::FrameworkElement const& root);
// То же само: при открытии окна, смене режима и появлении новых строк. Держать полем окна.
class TouchLink {
public:
    explicit TouchLink(mux::FrameworkElement const& root);
    ~TouchLink();
    TouchLink(const TouchLink&) = delete;
    TouchLink& operator=(const TouchLink&) = delete;

private:
    int token_ = 0;
};

// Фокус клавиатуры на самом элементе или внутри него. Нужен перед отключением, скрытием или заменой элемента:
// WinUI тогда переводит фокус на соседний, и повторный Enter нажал бы уже его.
bool holdsFocus(mux::UIElement const& element);

// Кисть темы конкретного элемента: Application.Resources отдаёт кисть темы приложения, а не окна.
mux::Media::Brush brush(mux::FrameworkElement const& element, std::wstring_view key);

// Картинка из памяти без записи на диск. Большие кадры уменьшаются до maxSide.
mux::Media::ImageSource toBitmap(const Image& image, int maxSide = 0);

// Сообщение экранному диктору без перевода фокуса. important прерывает текущую речь.
void announce(mux::UIElement const& element, std::wstring_view message, bool important = false);
// Появление за 140 мс со сдвигом 4 пикселя; при уменьшенном движении — сразу.
void slideIn(mux::UIElement const& element);

}  // namespace sk::ui
