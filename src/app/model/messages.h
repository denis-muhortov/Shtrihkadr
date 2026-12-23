#pragma once
#include <filesystem>
#include <string>

#include "../../core/base/error.h"
#include "../../core/base/time.h"
#include "../../core/files/naming.h"
#include "../../core/geometry/geometry.h"
#include "../../core/session/session_machine.h"

namespace sk {

// Тексты для пользователя. Коды ошибок сюда приходят уже без путей и чужих названий.
std::wstring errorText(const Error& error);
// Причина остановки ролика не по команде пользователя; пусто для обычного «Стоп».
std::wstring stopReasonText(StopReason reason);
// Что мешает продолжить либо почему стоит пауза; пусто для ручной паузы.
std::wstring pauseText(PauseReason reason, RejectReason blocker);

std::wstring sizeText(SizeI size);               // «2560 × 1440»
std::wstring bytesText(std::uint64_t bytes);     // «14,2 МБ»
std::wstring durationText(Ticks duration);       // «00:12», после часа «1:02:03»
std::wstring minutesText(std::int64_t seconds);  // «3 минуты», «меньше минуты»
// Русское склонение: plural(2, L"кадр", L"кадра", L"кадров").
std::wstring plural(std::int64_t n, const wchar_t* one, const wchar_t* few, const wchar_t* many);

LocalDateTime localNow();
std::int64_t unixNow();

}  // namespace sk
