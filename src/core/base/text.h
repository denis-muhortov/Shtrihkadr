#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace sk {

std::string toUtf8(std::wstring_view text);    // wchar_t: UTF-16 в Windows, UTF-32 в Linux
std::wstring toWide(std::string_view utf8);    // неверные байты заменяются на U+FFFD
std::string pathToUtf8(const std::filesystem::path& path);
std::filesystem::path pathFromUtf8(std::string_view utf8);

// Сравнение без учёта регистра для латиницы и кириллицы (поиск окон).
bool containsNoCase(std::wstring_view text, std::wstring_view needle);

}  // namespace sk
