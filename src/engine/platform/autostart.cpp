#include "autostart.h"

#include <string>

#include "registry.h"

namespace sk {
namespace {

constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kApprovedKey =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
constexpr const wchar_t* kValue = L"Shtrihkadr";

// Первый байт: чётный — запись разрешена, нечётный — пользователь выключил её в Windows.
bool disabledByWindows() {
    BYTE data[64]{};
    DWORD size = sizeof(data);
    const LSTATUS status =
        ::RegGetValueW(HKEY_CURRENT_USER, kApprovedKey, kValue, RRF_RT_REG_BINARY, nullptr, data, &size);
    return status == ERROR_SUCCESS && size > 0 && (data[0] & 1) != 0;
}

Error registryError(LSTATUS status) {
    return Error{status == ERROR_ACCESS_DENIED ? ErrorCode::AccessDenied : ErrorCode::FileFailed,
                 static_cast<std::int32_t>(status)};
}

std::wstring modulePath() {
    std::wstring path(MAX_PATH, L'\0');
    while (path.size() <= 32'768) {
        const DWORD length = ::GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0) return {};
        if (length < path.size()) {
            path.resize(length);
            return path;
        }
        path.resize(path.size() * 2);
    }
    return {};
}

Error writeRunValue() {
    const std::wstring exe = modulePath();
    if (exe.empty()) return lastError(ErrorCode::FileFailed);
    const std::wstring command = L"\"" + exe + L"\" --login";
    HKEY raw = nullptr;
    LSTATUS status = ::RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &raw, nullptr);
    if (status != ERROR_SUCCESS) return registryError(status);
    const UniqueRegKey key(raw);
    status = ::RegSetValueExW(key.get(), kValue, 0, REG_SZ, reinterpret_cast<const BYTE*>(command.c_str()),
                              static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    return status == ERROR_SUCCESS ? Error{} : registryError(status);
}

}  // namespace

AutostartState autostartState() {
    if (!registryString(HKEY_CURRENT_USER, kRunKey, kValue)) return AutostartState::Off;
    return disabledByWindows() ? AutostartState::DisabledByWindows : AutostartState::On;
}

Error setAutostart(bool enabled) {
    if (!enabled) {
        const LSTATUS status = ::RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kValue);
        if (status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND) return {};
        return registryError(status);
    }
    if (const Error error = writeRunValue()) return error;
    // Выбор пользователя в Windows не отменяем: интерфейс откроет «Автозагрузку».
    if (disabledByWindows()) return Error{ErrorCode::AccessDenied, ERROR_ACCESS_DENIED};
    return {};
}

}  // namespace sk
