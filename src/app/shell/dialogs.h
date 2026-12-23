#pragma once
#include <windows.h>

#include <filesystem>
#include <optional>

namespace sk {

// Системные диалоги выбора. nullopt — пользователь отменил: прежний путь остаётся.
std::optional<std::filesystem::path> pickFolder(HWND owner, const std::filesystem::path& start);

enum class FilePick : unsigned char { Video, Shot };
std::optional<std::filesystem::path> pickFile(HWND owner, FilePick kind, const std::filesystem::path& start);

// Место для отчёта диагностики.
std::optional<std::filesystem::path> pickReportPath(HWND owner);

}  // namespace sk
