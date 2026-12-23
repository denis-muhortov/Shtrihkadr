#include "../../engine/platform/win.h"  // первым: unknwn.h должен предшествовать C++/WinRT
#include "stores.h"

#include <optional>

#include "../../engine/platform/journal.h"
#include "../../engine/platform/shell.h"

namespace sk {
namespace {

std::filesystem::path settingsPath() { return appDataFolder() / L"settings.json"; }
std::filesystem::path historyPath() { return appDataFolder() / L"history.json"; }

std::optional<Json> loadJson(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return std::nullopt;
    const auto text = readFile(path);
    if (!text) {
        journalError("store.read", text.error());
        return std::nullopt;
    }
    if (auto json = Json::parse(*text)) return json;
    auto broken = path;
    broken += L".broken";
    std::filesystem::rename(path, broken, ec);
    journal("store.broken");
    return std::nullopt;
}

// Флажок «Показывать панель поверх окон» из установщика. Применяется один раз.
bool takeInstallerChoice(Settings& settings) {
    constexpr const wchar_t* kKey = L"Software\\Shtrihkadr";
    constexpr const wchar_t* kValue = L"AlwaysOnTop";
    DWORD value = 0, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kKey, kValue, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
        return false;
    settings.general.alwaysOnTop = value != 0;
    RegDeleteKeyValueW(HKEY_CURRENT_USER, kKey, kValue);
    return true;
}

}  // namespace

Settings loadSettings() {
    Settings settings;
    if (const auto json = loadJson(settingsPath())) settings = settingsFromJson(*json);
    normalize(settings);
    if (takeInstallerChoice(settings)) {
        if (const Error error = storeSettings(settings)) journalError("settings.store", error);
    }
    return settings;
}

Error storeSettings(const Settings& settings) {
    return writeFileAtomic(settingsPath(), settingsToJson(settings).dump());
}

History loadHistory() {
    if (const auto json = loadJson(historyPath())) return History::fromJson(*json);
    return {};
}

Error storeHistory(const History& history) { return writeFileAtomic(historyPath(), history.toJson().dump()); }

}  // namespace sk
