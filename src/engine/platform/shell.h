#pragma once
#include <filesystem>
#include <vector>

#include "../../core/files/save_paths.h"
#include "win.h"

namespace sk {

KnownFolders knownFolders();                       // SHGetKnownFolderPath, без жёстко заданных путей
std::vector<std::filesystem::path> syncRoots();    // каталоги OneDrive, Dropbox и подобных у пользователя
std::filesystem::path appDataFolder();             // %LOCALAPPDATA%\Shtrihkadr, создаётся; SK_DATA_DIR подменяет в тестах

// Создаёт папку при необходимости и проверяет запись пробным файлом.
Error probeFolder(const std::filesystem::path& folder);
Result<std::uint64_t> freeSpace(const std::filesystem::path& folder);

// Запись во временный файл рядом и атомарная замена с FlushFileBuffers.
Error writeFileAtomic(const std::filesystem::path& path, const std::string& data);
Result<std::string> readFile(const std::filesystem::path& path, std::size_t limit = 16u << 20);
// Перенос без перезаписи; между дисками — копирование с проверкой размера и удалением исходника.
Error moveFileNoReplace(const std::filesystem::path& from, const std::filesystem::path& to);

Error openWithDefaultApp(const std::filesystem::path& file);
Error revealInExplorer(const std::filesystem::path& file);
Error openFolder(const std::filesystem::path& folder);
Error openSettingsUri(const wchar_t* uri);  // ms-settings:…
Error moveToRecycleBin(const std::filesystem::path& file);
Error copyFileToClipboard(HWND owner, const std::filesystem::path& file);  // CF_HDROP

}  // namespace sk
