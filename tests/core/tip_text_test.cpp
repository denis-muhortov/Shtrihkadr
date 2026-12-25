#include "../check.h"

#include "../../src/core/ui/tip_text.h"

using namespace sk;

TEST(tip_text_repeats_row_with_details) {
    CHECK(tipRepeats(L"Экран 1, 3440 × 1440 · Основной", {L"1", L"Экран 1", L"3440 × 1440 · Основной"}));
    CHECK(tipRepeats(L"Скрыть участок", {L"Скрыть участок…"}));
    CHECK(tipRepeats(L"Готово", {L"Готово"}));
}

TEST(tip_text_keeps_what_is_not_visible) {
    CHECK(!tipRepeats(L"Запись · Ctrl+Alt+R", {L"Запись"}));
    CHECK(!tipRepeats(L"Источник: Экран 1", {L"Экран 1"}));
    CHECK(!tipRepeats(L"Показать номера экранов", {L"Определить"}));
    CHECK(!tipRepeats(L"Звук компьютера", {}));
    // Обрезанное название вызывающий не передаёт: остаются номер и размер, подсказка нужна.
    CHECK(!tipRepeats(L"Экран 1, 3440 × 1440", {L"1", L"3440 × 1440"}));
}

TEST(tip_text_survives_blank_and_repeated_parts) {
    CHECK(tipRepeats(L"", {}));
    CHECK(!tipRepeats(L"Окно", {L"", L" ", L"…"}));
    CHECK(tipRepeats(L"Окно, Окно", {L"Окно"}));
}
