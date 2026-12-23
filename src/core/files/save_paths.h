#pragma once
#include <filesystem>

#include "../settings/settings.h"
#include "naming.h"

namespace sk {

struct KnownFolders {
    std::filesystem::path videos;    // FOLDERID_Videos
    std::filesystem::path pictures;  // FOLDERID_Pictures
    std::filesystem::path profile;   // FOLDERID_Profile
};

inline constexpr const wchar_t* kAppFolder = L"Штрихкадр";

std::filesystem::path standardFolder(MediaKind kind, const KnownFolders& known);
// Куда сохранить с учётом режима. Недоступность не проверяется и папка молча не подменяется.
std::filesystem::path resolveFolder(MediaKind kind, const FolderSettings& settings, const KnownFolders& known);

// Папка ведёт в сеть или известный каталог синхронизации (OneDrive, Dropbox, Яндекс.Диск, Google Drive…).
enum class FolderPlace : std::uint8_t { Local, Network, Synced };
FolderPlace classifyFolder(const std::filesystem::path& path, const std::vector<std::filesystem::path>& syncRoots);

// Подпапка фрагментов рядом с будущим MP4: тот же диск, поэтому проверка места честная.
inline constexpr const wchar_t* kRecoveryFolder = L"Незавершённые записи";

}  // namespace sk
