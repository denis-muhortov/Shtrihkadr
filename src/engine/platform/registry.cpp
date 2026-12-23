#include "registry.h"

namespace sk {

std::optional<std::wstring> registryString(HKEY root, const wchar_t* subKey, const wchar_t* value) {
    // Значение может вырасти между запросом размера и чтением.
    for (int attempt = 0; attempt < 3; ++attempt) {
        DWORD bytes = 0;
        if (::RegGetValueW(root, subKey, value, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS) break;
        std::wstring text(bytes / sizeof(wchar_t) + 1, L'\0');
        bytes = static_cast<DWORD>(text.size() * sizeof(wchar_t));
        const LSTATUS status = ::RegGetValueW(root, subKey, value, RRF_RT_REG_SZ, nullptr, text.data(), &bytes);
        if (status == ERROR_MORE_DATA) continue;
        if (status != ERROR_SUCCESS) break;
        text.resize(::wcsnlen(text.c_str(), text.size()));
        return text;
    }
    return std::nullopt;
}

}  // namespace sk
