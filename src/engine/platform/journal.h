#pragma once
#include <string>
#include <string_view>

#include "../../core/base/error.h"

namespace sk {

// Локальный циклический журнал: %LOCALAPPDATA%\Shtrihkadr\logs\events.log, до 512 КБ и один
// предыдущий файл. Поля event и detail — только постоянные латинские идентификаторы и числа.
// Запрещены заголовки окон, пути, текст пользователя, координаты действий и клавиши.
void journal(std::string_view event, std::string_view detail = {});
void journalError(std::string_view event, const Error& error);
std::string journalText();  // для просмотра и экспорта по команде пользователя

}  // namespace sk
