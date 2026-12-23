#pragma once
#include <cstdint>
#include <functional>
#include <string>

#include "settings_rows.h"

// Выбор цвета из палитры: кнопка с образцом и названием, варианты в меню.
namespace sk::prefs {

void colorPicker(Form& form, const Label& label, std::function<std::uint32_t()> get,
                 std::function<void(std::uint32_t)> set);

}  // namespace sk::prefs
