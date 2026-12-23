#pragma once
#include "../../core/files/history.h"
#include "../../core/settings/settings.h"
#include "../../core/base/error.h"

namespace sk {

// Настройки и история в папке приложения. Повреждённый файл сохраняется рядом с расширением
// .broken и не мешает запуску: действуют исходные значения.
Settings loadSettings();
Error storeSettings(const Settings& settings);
History loadHistory();
Error storeHistory(const History& history);

}  // namespace sk
