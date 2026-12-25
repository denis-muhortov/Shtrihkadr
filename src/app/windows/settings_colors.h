#pragma once
#include <cstdint>
#include <functional>
#include <string>

#include "settings_rows.h"

// Выбор цвета из палитры: кнопка с образцом и названием, варианты в меню.
namespace sk::prefs {

// compact — только образец, название остаётся в подсказке и имени кнопки; title — имя действия.
mux::Controls::Button colorButton(Form& form, std::wstring_view title, std::wstring_view id,
                                  std::function<std::uint32_t()> get, std::function<void(std::uint32_t)> set,
                                  bool compact);

void colorPicker(Form& form, const Label& label, std::function<std::uint32_t()> get,
                 std::function<void(std::uint32_t)> set);

}  // namespace sk::prefs
