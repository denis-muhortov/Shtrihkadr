#pragma once
// Что тестам разрешено только на одноразовом стенде. Переменные ставят сценарии CI.
#include <cstdio>

#include "../../src/engine/platform/win.h"

namespace sktest {

inline bool onStand(const wchar_t* variable, const char* why) {
    if (::GetEnvironmentVariableW(variable, nullptr, 0) != 0) return true;
    std::printf("  ПРОПУСК: %s\n", why);
    return false;
}

// На чужом компьютере микрофон записал бы живой голос, а захват динамика — уведомления.
inline bool microphoneAllowed() {
    return onStand(L"SK_TEST_MICROPHONE", "микрофон включается только на стенде, SK_TEST_MICROPHONE=1");
}

}  // namespace sktest
