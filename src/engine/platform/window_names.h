#pragma once
// Внутреннее для списка окон: понятное имя программы по процессу.
#include <string>

#include "win.h"

namespace sk {

std::wstring processImagePath(DWORD processId);  // пусто, если процесс недоступен
// FileDescription из ресурсов версии, иначе имя файла без расширения.
std::wstring appDisplayName(const std::wstring& exePath);

}  // namespace sk
