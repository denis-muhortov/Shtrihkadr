#pragma once
// Папка фрагментов сеанса, её блокировка и перечень сеансов в папке приложения.
#include <filesystem>
#include <string>
#include <vector>

#include "../platform/win.h"

namespace sk::record {

// Папка <videos>/Незавершённые записи/<id> с удерживаемой блокировкой session.lock.
class SessionFolder {
public:
    static constexpr const wchar_t* kLockName = L"session.lock";

    SessionFolder() = default;
    // Новая папка: создаётся, блокируется и записывается в перечень.
    static Result<SessionFolder> create(const std::filesystem::path& videos, const std::filesystem::path& sessions);
    // Захватить существующую. Busy — её пишет или восстанавливает кто-то другой.
    static Result<SessionFolder> open(const std::filesystem::path& folder);

    const std::filesystem::path& path() const { return path_; }
    const std::string& id() const { return id_; }
    bool valid() const { return !path_.empty(); }
    void unlock() { lock_.reset(); }
    // Удалить фрагменты, пустые созданные папки и строку перечня. Только когда материал не нужен.
    void remove() noexcept;

private:
    std::filesystem::path path_;
    std::filesystem::path sessions_;  // пусто для открытой существующей папки
    std::string id_;
    UniqueFile lock_;
};

std::vector<std::filesystem::path> readSessionIndex(const std::filesystem::path& sessions);
Error addToSessionIndex(const std::filesystem::path& sessions, const std::filesystem::path& folder);
Error removeFromSessionIndex(const std::filesystem::path& sessions, const std::filesystem::path& folder);

}  // namespace sk::record
