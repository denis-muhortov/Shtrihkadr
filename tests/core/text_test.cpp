#include <string>

#include "../../src/core/base/text.h"
#include "../check.h"

using namespace sk;

TEST(text_utf8_round_trip_with_cyrillic_and_astral) {
    const std::wstring wide = L"Штрихкадр 😀 ё A";
    const std::string utf8 = "Штрихкадр 😀 ё A";
    CHECK(toUtf8(wide) == utf8);
    CHECK(toWide(utf8) == wide);
    CHECK(toUtf8(L"").empty());
    CHECK(toWide("").empty());
}

TEST(text_invalid_utf8_becomes_replacement_char) {
    CHECK(toWide("a\x80z") == L"a\xFFFDz");                // одиночный продолжающий байт
    CHECK(toWide("\xC0\xAF") == L"\xFFFD\xFFFD");          // удлинённая запись «/»
    CHECK(toWide("\xE2\x82") == L"\xFFFD");                // обрыв последовательности
    CHECK(toWide("\xED\xA0\x80") == L"\xFFFD\xFFFD\xFFFD");  // суррогат в UTF-8
    CHECK(toWide("\xF5x") == L"\xFFFDx");
}

TEST(text_lone_surrogate_is_replaced) {
    const std::wstring lone(1, static_cast<wchar_t>(0xD800));
    CHECK(toUtf8(lone) == "\xEF\xBF\xBD");
}

TEST(text_path_round_trip) {
    const std::string utf8 = "каталог/Запись 1.mp4";
    CHECK(pathToUtf8(pathFromUtf8(utf8)) == utf8);
}

TEST(text_contains_no_case_latin_and_cyrillic) {
    CHECK(containsNoCase(L"Google Chrome", L"chrome"));
    CHECK(containsNoCase(L"Блокнот — Ёжик.txt", L"ёЖИК"));
    CHECK(containsNoCase(L"ПРОВОДНИК", L"проводник"));
    CHECK(containsNoCase(L"abc", L""));
    CHECK(!containsNoCase(L"", L"a"));
    CHECK(!containsNoCase(L"Блокнот", L"блокноты"));
}
