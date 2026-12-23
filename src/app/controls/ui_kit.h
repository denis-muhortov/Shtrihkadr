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

// Меню: пункт со значком, подписью и сочетанием. Меню раскрывается отдельным окном и не обрезается панелью.
mux::Controls::MenuFlyout makeMenu();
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
// Кисть темы конкретного элемента: Application.Resources отдаёт кисть темы приложения, а не окна.
mux::Media::Brush brush(mux::FrameworkElement const& element, std::wstring_view key);

// Картинка из памяти без записи на диск. Большие кадры уменьшаются до maxSide.
mux::Media::ImageSource toBitmap(const Image& image, int maxSide = 0);

// Сообщение экранному диктору без перевода фокуса. important прерывает текущую речь.
void announce(mux::UIElement const& element, std::wstring_view message, bool important = false);
// Появление за 140 мс со сдвигом 4 пикселя; при уменьшенном движении — сразу.
void slideIn(mux::UIElement const& element);

}  // namespace sk::ui
