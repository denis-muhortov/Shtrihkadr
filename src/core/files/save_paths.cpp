#include "save_paths.h"

#include <string>
#include <string_view>

#include "../base/text.h"

namespace sk {
namespace {

bool isSeparator(wchar_t c) { return c == L'\\' || c == L'/'; }

bool equalsNoCase(std::wstring_view a, std::wstring_view b) { return a.size() == b.size() && containsNoCase(a, b); }

// Разбор по строке, а не через filesystem::path: пути Windows проверяются и в тестах под Linux.
std::vector<std::wstring> components(std::wstring_view text) {
    std::vector<std::wstring> out;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i < text.size() && !isSeparator(text[i])) continue;
        const std::wstring_view part = text.substr(start, i - start);
        start = i + 1;
        if (part.empty() || part == L".") continue;
        if (part == L"..") {
            if (!out.empty()) out.pop_back();
        } else {
            out.emplace_back(part);
        }
    }
    return out;
}

struct Parsed {
    bool network = false;
    std::vector<std::wstring> parts;
};

Parsed parse(const std::filesystem::path& path) {
    const std::wstring wide = toWide(pathToUtf8(path));
    std::wstring_view text = wide;
    Parsed result;
    if (text.size() >= 2 && isSeparator(text[0]) && isSeparator(text[1])) {
        const bool device = text.size() >= 4 && (text[2] == L'?' || text[2] == L'.') && isSeparator(text[3]);
        if (!device) {
            result.network = true;
        } else {
            text.remove_prefix(4);
            result.network = text.size() >= 4 && equalsNoCase(text.substr(0, 3), L"UNC") && isSeparator(text[3]);
        }
    }
    result.parts = components(text);
    return result;
}

bool isSyncFolderName(std::wstring_view name) {
    for (const wchar_t* exact : {L"OneDrive", L"Dropbox", L"Yandex.Disk", L"YandexDisk", L"Яндекс.Диск",
                                 L"ЯндексДиск", L"Google Drive", L"GoogleDrive", L"Google Диск", L"My Drive",
                                 L"Мой диск", L"iCloudDrive", L"iCloud Drive"}) {
        if (equalsNoCase(name, exact)) return true;
    }
    // Рабочие учётные записи: «OneDrive - Организация», «Dropbox (Команда)».
    for (const std::wstring_view prefix : {std::wstring_view(L"OneDrive - "), std::wstring_view(L"Dropbox (")}) {
        if (name.size() > prefix.size() && equalsNoCase(name.substr(0, prefix.size()), prefix)) return true;
    }
    return false;
}

bool isUnder(const std::vector<std::wstring>& parts, const std::vector<std::wstring>& root) {
    if (root.empty() || parts.size() < root.size()) return false;
    for (std::size_t i = 0; i < root.size(); ++i) {
        if (!equalsNoCase(parts[i], root[i])) return false;
    }
    return true;
}

std::filesystem::path chosen(const std::string& folder, MediaKind kind, const KnownFolders& known) {
    return folder.empty() ? standardFolder(kind, known) : pathFromUtf8(folder);
}

}  // namespace

std::filesystem::path standardFolder(MediaKind kind, const KnownFolders& known) {
    const auto& base = kind == MediaKind::Video ? known.videos : known.pictures;
    return base / pathFromUtf8(toUtf8(kAppFolder));
}

std::filesystem::path outsideRecovery(const std::filesystem::path& path) {
    const auto recovery = pathFromUtf8(toUtf8(kRecoveryFolder));
    std::filesystem::path before;
    for (const auto& part : path) {
        if (part == recovery) return before.empty() ? path : before;
        before /= part;
    }
    return path;
}

std::filesystem::path resolveFolder(MediaKind kind, const FolderSettings& settings, const KnownFolders& known) {
    switch (settings.mode) {
        case FolderMode::Shared: return outsideRecovery(chosen(settings.shared, kind, known));
        case FolderMode::Separate:
            return outsideRecovery(chosen(kind == MediaKind::Video ? settings.videos : settings.shots, kind, known));
        case FolderMode::Standard: break;
    }
    return standardFolder(kind, known);
}

void confirmFolder(FolderSettings& settings, MediaKind kind) {
    const bool both = settings.mode == FolderMode::Shared;
    if (both || kind == MediaKind::Video) settings.videosConfirmed = true;
    if (both || kind == MediaKind::Shot) settings.shotsConfirmed = true;
}

bool folderConfirmed(const FolderSettings& settings, MediaKind kind) {
    return kind == MediaKind::Video ? settings.videosConfirmed : settings.shotsConfirmed;
}

void chooseFolder(FolderSettings& settings, MediaKind kind, const std::filesystem::path& path) {
    if (settings.mode == FolderMode::Standard) {
        // Прежние раздельные пути не должны ожить: второй вид остаётся там, где был.
        (kind == MediaKind::Video ? settings.shots : settings.videos).clear();
        settings.mode = FolderMode::Separate;
    }
    if (settings.mode == FolderMode::Shared) settings.shared = pathToUtf8(path);
    else (kind == MediaKind::Video ? settings.videos : settings.shots) = pathToUtf8(path);
    confirmFolder(settings, kind);
}

// Стандартная папка тоже бывает перенаправлена, поэтому вопрос о ней задаётся заново.
void resetFolder(FolderSettings& settings, MediaKind kind) {
    const bool both = settings.mode == FolderMode::Shared;
    if (both) settings.mode = FolderMode::Standard;
    else (kind == MediaKind::Video ? settings.videos : settings.shots).clear();
    if (both || kind == MediaKind::Video) settings.videosConfirmed = false;
    if (both || kind == MediaKind::Shot) settings.shotsConfirmed = false;
}

// Вид, вернувшийся из своей папки в стандартную, о ней ещё не спрашивали. Своя папка выбрана осознанно.
void setFolderMode(FolderSettings& settings, FolderMode mode) {
    const auto own = [&settings](MediaKind kind) -> std::string {
        if (settings.mode == FolderMode::Shared) return settings.shared;
        if (settings.mode == FolderMode::Separate) return kind == MediaKind::Video ? settings.videos : settings.shots;
        return {};
    };
    const std::string videos = own(MediaKind::Video), shots = own(MediaKind::Shot);
    settings.mode = mode;
    if (!videos.empty() && own(MediaKind::Video).empty()) settings.videosConfirmed = false;
    if (!shots.empty() && own(MediaKind::Shot).empty()) settings.shotsConfirmed = false;
}

// Подключённый сетевой диск с буквой по строке не распознать: это проверяет вызывающий через Win32.
FolderPlace classifyFolder(const std::filesystem::path& path, const std::vector<std::filesystem::path>& syncRoots) {
    const Parsed target = parse(path);
    if (target.network) return FolderPlace::Network;
    for (const std::wstring& part : target.parts) {
        if (isSyncFolderName(part)) return FolderPlace::Synced;
    }
    for (const auto& root : syncRoots) {
        if (isUnder(target.parts, parse(root).parts)) return FolderPlace::Synced;
    }
    return FolderPlace::Local;
}

}  // namespace sk
