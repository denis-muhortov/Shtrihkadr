#pragma once
#include <functional>

#include "../controls/ui_kit.h"

// Раскладка настроек: карточки со строками, перенос под подпись при нехватке ширины и мелкие анимации.
// Обработчики держат элементы только слабыми ссылками: цикл не дал бы освободить окно.
namespace sk::prefs {

namespace mux = winrt::Microsoft::UI::Xaml;

enum class Slot {
    Row,     // строка «название — элемент» со своими полями
    Block,   // отдельный блок: поля сверху и снизу
    Joined,  // продолжение строки над ним, без разделителя
};

mux::Controls::Border makeCard();
// Кладёт элемент в карточку. Видимость строки следует за элементом, разделитель стоит только между видимыми,
// карточка без видимых строк скрыта.
mux::Controls::Border addSlot(mux::Controls::Border const& card, mux::UIElement const& element, Slot kind);

// Вызывает place(ширина родителя) при изменении размеров родителя или самого элемента.
void onWidth(mux::FrameworkElement const& parent, mux::FrameworkElement const& element,
             std::function<void(double)> place);
double naturalWidth(mux::Controls::StackPanel const& line);                 // ширина ряда в одну строку
void turn(mux::Controls::StackPanel const& line, double width);             // столбиком, когда не помещается
mux::Controls::Border wrapping(mux::Controls::StackPanel const& line);      // ряд кнопок с переносом

// Переключатель без подписей «Вкл./Выкл.», прижатый к правому краю.
mux::Controls::ToggleSwitch makeSwitch();
// Щелчок по строке переключает один раз: щелчок по самому переключателю обрабатывает только он.
void rowToggles(mux::Controls::Grid const& row, mux::Controls::ToggleSwitch const& box);
// Показать или скрыть; появившееся на глазах выезжает плавно.
void reveal(mux::UIElement const& element, bool visible);

}  // namespace sk::prefs
