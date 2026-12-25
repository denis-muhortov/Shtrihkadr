#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace sk {

// Подсказка ничего не добавляет к текстам, которые элемент уже показывает целиком. Знаки и пробелы не в счёт:
// строка «Экран 1» с подписью «3440 × 1440» и подсказка «Экран 1, 3440 × 1440» говорят одно и то же.
bool tipRepeats(std::wstring_view tip, std::vector<std::wstring> shown);

}  // namespace sk
