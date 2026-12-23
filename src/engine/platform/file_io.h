#pragma once
// Внутреннее: общее для модулей движка, которые пишут файлы.
#include <cstddef>
#include <filesystem>

#include "win.h"

namespace sk {

Error fileError(DWORD code);
// Уникальное короткое имя в той же папке: перенос на место остаётся атомарным.
std::filesystem::path tempSibling(const std::filesystem::path& path);
// Только новый файл, с FlushFileBuffers; при ошибке недописанный файл удаляется.
Error writeNewFile(const std::filesystem::path& path, const void* data, std::size_t size);

}  // namespace sk
