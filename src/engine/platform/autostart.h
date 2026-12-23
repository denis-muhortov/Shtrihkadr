#pragma once
#include "win.h"

namespace sk {

enum class AutostartState : std::uint8_t { Off, On, DisabledByWindows };

// HKCU\…\Run, значение «Shtrihkadr», команда «"<exe>" --login».
// DisabledByWindows — пользователь выключил запись в «Автозагрузке» Windows (StartupApproved\Run):
// программа показывает это состояние и не включает запуск обратно сама.
AutostartState autostartState();
Error setAutostart(bool enabled);

}  // namespace sk
