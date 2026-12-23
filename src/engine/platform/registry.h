#pragma once
// Внутреннее: чтение реестра для модулей движка.
#include <optional>
#include <string>

#include "win.h"

namespace sk {

struct RegKeyTraits {
    using Handle = HKEY;
    static Handle invalid() { return nullptr; }
    static void close(Handle h) { ::RegCloseKey(h); }
};
using UniqueRegKey = Unique<RegKeyTraits>;

// Строковое значение (REG_EXPAND_SZ разворачивается). nullopt, если нет или другой тип.
std::optional<std::wstring> registryString(HKEY root, const wchar_t* subKey, const wchar_t* value);

}  // namespace sk
