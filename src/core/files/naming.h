#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace sk {

struct LocalDateTime { int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0; };
enum class MediaKind : std::uint8_t { Video, Shot };

// «Запись_2026-12-23_14-08-07.mp4», «Снимок_2026-12-23_14-09-03.png».
std::wstring defaultFileName(MediaKind kind, const LocalDateTime& when);

// Свободное имя: при совпадении «Имя (2).ext», «Имя (3).ext»… exists подменяется в тестах.
using ExistsFn = std::function<bool(const std::filesystem::path&)>;
std::filesystem::path uniquePath(const std::filesystem::path& folder, const std::wstring& fileName,
                                 const ExistsFn& exists);

// Проверка имени, введённого пользователем при переименовании. Пустая строка — имя годится,
// иначе готовый текст ошибки. Расширение дописывает вызывающий.
std::wstring validateFileStem(std::wstring_view stem);

}  // namespace sk
