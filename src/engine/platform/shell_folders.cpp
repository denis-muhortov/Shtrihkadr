#include "shell.h"

#include <knownfolders.h>
#include <shlobj.h>

#include <algorithm>

#include "../../core/base/json.h"
#include "../../core/base/text.h"
#include "registry.h"

namespace sk {
namespace {

std::filesystem::path knownFolder(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    // Без проверки: путь недоступного диска всё равно нужен, о нём сообщит probeFolder.
    const HRESULT hr = ::SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &raw);
    std::filesystem::path result;
    if (SUCCEEDED(hr) && raw != nullptr) result = raw;
    ::CoTaskMemFree(raw);
    return result;
}

std::wstring environment(const wchar_t* name) {
    std::wstring value(32'768, L'\0');
    const DWORD length = ::GetEnvironmentVariableW(name, value.data(), static_cast<DWORD>(value.size()));
    value.resize(length < value.size() ? length : 0);
    return value;
}

void addRoot(std::vector<std::filesystem::path>& roots, const std::filesystem::path& path) {
    if (path.empty() || !path.is_absolute()) return;
    const bool known = std::any_of(roots.begin(), roots.end(), [&path](const std::filesystem::path& other) {
        return ::lstrcmpiW(other.c_str(), path.c_str()) == 0;
    });
    if (!known) roots.push_back(path);
}

void addOneDriveAccounts(std::vector<std::filesystem::path>& roots) {
    constexpr const wchar_t* kAccounts = L"Software\\Microsoft\\OneDrive\\Accounts";
    HKEY raw = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, kAccounts, 0, KEY_READ, &raw) != ERROR_SUCCESS) return;
    const UniqueRegKey key(raw);
    for (DWORD index = 0; index < 32; ++index) {
        wchar_t name[256]{};
        DWORD length = 256;
        if (::RegEnumKeyExW(key.get(), index, name, &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        if (const auto folder = registryString(key.get(), name, L"UserFolder")) addRoot(roots, *folder);
    }
}

void addDropbox(std::vector<std::filesystem::path>& roots, const std::filesystem::path& appData) {
    if (appData.empty()) return;
    const Result<std::string> text = readFile(appData / L"Dropbox" / L"info.json", 1u << 20);
    if (!text) return;  // Dropbox не установлен
    const std::optional<Json> info = Json::parse(*text);
    if (!info) return;
    for (const auto& [account, value] : info->asObject()) {
        const std::string path = value["path"].asString();
        if (!path.empty()) addRoot(roots, pathFromUtf8(path));
    }
}

}  // namespace

KnownFolders knownFolders() {
    KnownFolders folders;
    folders.videos = knownFolder(FOLDERID_Videos);
    folders.pictures = knownFolder(FOLDERID_Pictures);
    folders.profile = knownFolder(FOLDERID_Profile);
    return folders;
}

std::vector<std::filesystem::path> syncRoots() {
    std::vector<std::filesystem::path> roots;
    for (const wchar_t* name : {L"OneDrive", L"OneDriveConsumer", L"OneDriveCommercial"}) {
        addRoot(roots, environment(name));
    }
    addOneDriveAccounts(roots);
    addDropbox(roots, knownFolder(FOLDERID_RoamingAppData));
    addDropbox(roots, knownFolder(FOLDERID_LocalAppData));

    // Яндекс.Диск, Google Drive и iCloud не публикуют устойчивого списка: берём только
    // существующие папки с их обычными именами в профиле.
    const std::filesystem::path profile = knownFolder(FOLDERID_Profile);
    if (!profile.empty()) {
        for (const wchar_t* name : {L"YandexDisk", L"Yandex.Disk", L"Google Drive", L"My Drive", L"Мой диск",
                                    L"iCloudDrive"}) {
            std::error_code ignored;
            if (std::filesystem::is_directory(profile / name, ignored)) addRoot(roots, profile / name);
        }
    }
    return roots;
}

std::filesystem::path appDataFolder() {
    std::filesystem::path folder = environment(L"SK_DATA_DIR");
    if (folder.empty()) {
        std::filesystem::path local = knownFolder(FOLDERID_LocalAppData);
        if (local.empty()) local = environment(L"LOCALAPPDATA");
        if (local.empty()) return {};
        folder = local / L"Shtrihkadr";
    }
    // Ошибку создания увидит тот, кто будет писать: здесь вернуть её некуда.
    std::error_code ignored;
    std::filesystem::create_directories(folder, ignored);
    return folder;
}

}  // namespace sk
