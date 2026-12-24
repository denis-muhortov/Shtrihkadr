#include "session_store.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <system_error>
#include <thread>

#include "../../core/base/json.h"
#include "../../core/base/text.h"
#include "../../core/files/recovery_manifest.h"
#include "../../core/files/save_paths.h"
#include "../platform/clock.h"
#include "../platform/journal.h"
#include "../platform/shell.h"

namespace sk::record {
namespace {

constexpr const wchar_t* kIndexName = L"sessions.json";

std::mutex& indexMutex() {
    static std::mutex mutex;
    return mutex;
}

std::string newSessionId() {
    static std::atomic<unsigned> counter{0};
    const LocalDateTime t = localDateTime();
    char text[80] = {};
    std::snprintf(text, sizeof text, "%04d%02d%02d-%02d%02d%02d-%lu-%u-%llx", t.year, t.month, t.day, t.hour,
                  t.minute, t.second, static_cast<unsigned long>(::GetCurrentProcessId()), ++counter,
                  static_cast<unsigned long long>(now()) & 0xFFFFFFull);
    return text;
}

bool missing(const Error& error) {
    return error.native == ERROR_FILE_NOT_FOUND || error.native == ERROR_PATH_NOT_FOUND;
}

Result<UniqueFile> takeLock(const std::filesystem::path& folder) {
    UniqueFile file(::CreateFileW((folder / SessionFolder::kLockName).c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                                  nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file) {
        const DWORD code = ::GetLastError();
        return Error{code == ERROR_SHARING_VIOLATION ? ErrorCode::Busy : ErrorCode::FileFailed,
                     static_cast<std::int32_t>(code)};
    }
    return file;
}

// Нет файла — пустой перечень. Занятый или нечитаемый файл — ошибка: перезапись по пустому списку
// лишила бы прежние сеансы восстановления. Повреждённый откладывается в сторону.
Result<std::vector<std::filesystem::path>> readUnlocked(const std::filesystem::path& sessions) {
    std::vector<std::filesystem::path> folders;
    const auto file = sessions / kIndexName;
    auto text = readFile(file);
    for (int attempt = 0; !text && !missing(text.error()) && attempt < 5; ++attempt) {
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        text = readFile(file);
    }
    if (!text) {
        if (missing(text.error())) return folders;
        return text.error();
    }
    const auto json = Json::parse(text.value());
    if (!json) {
        journal("record.index", "damaged");
        std::error_code ec;
        std::filesystem::copy_file(file, sessions / L"sessions.damaged.json",
                                   std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) return Error{ErrorCode::FileFailed, ec.value()};
        return folders;
    }
    for (const Json& item : (*json)["sessions"].asArray()) {
        if (item.isString()) folders.push_back(pathFromUtf8(item.asString()));
    }
    return folders;
}

Error writeUnlocked(const std::filesystem::path& sessions, const std::vector<std::filesystem::path>& folders) {
    std::error_code ec;
    std::filesystem::create_directories(sessions, ec);
    if (ec) return Error{ErrorCode::FolderUnavailable, ec.value()};
    Json list = Json::array();
    for (const auto& folder : folders) list.push(pathToUtf8(folder));
    Json json = Json::object();
    json.set("version", 1).set("sessions", std::move(list));
    return writeFileAtomic(sessions / kIndexName, json.dump());
}

}  // namespace

std::vector<std::filesystem::path> readSessionIndex(const std::filesystem::path& sessions) {
    const std::lock_guard lock(indexMutex());
    auto folders = readUnlocked(sessions);
    if (!folders) {
        journalError("record.index", folders.error());
        return {};
    }
    return std::move(folders).value();
}

Error addToSessionIndex(const std::filesystem::path& sessions, const std::filesystem::path& folder) {
    const std::lock_guard lock(indexMutex());
    auto known = readUnlocked(sessions);
    if (!known) return known.error();
    auto folders = std::move(known).value();
    if (std::find(folders.begin(), folders.end(), folder) == folders.end()) folders.push_back(folder);
    return writeUnlocked(sessions, folders);
}

Error removeFromSessionIndex(const std::filesystem::path& sessions, const std::filesystem::path& folder) {
    const std::lock_guard lock(indexMutex());
    auto known = readUnlocked(sessions);
    if (!known) return known.error();
    auto folders = std::move(known).value();
    const auto end = std::remove(folders.begin(), folders.end(), folder);
    if (end == folders.end()) return {};
    folders.erase(end, folders.end());
    return writeUnlocked(sessions, folders);
}

Result<SessionFolder> SessionFolder::create(const std::filesystem::path& videos,
                                            const std::filesystem::path& sessions) {
    SessionFolder session;
    session.id_ = newSessionId();
    session.sessions_ = sessions;
    const auto parent = videos / kRecoveryFolder;
    std::error_code ec;
    std::filesystem::create_directories(parent, ec);
    if (ec) return Error{ErrorCode::FolderUnavailable, ec.value()};
    const auto folder = parent / pathFromUtf8(session.id_);
    if (!std::filesystem::create_directory(folder, ec) || ec) {
        return Error{ErrorCode::FolderUnavailable, ec.value()};
    }
    session.path_ = folder;
    auto lock = takeLock(folder);
    if (!lock) {
        session.remove();
        return lock.error();
    }
    session.lock_ = std::move(lock).value();
    if (const Error e = addToSessionIndex(sessions, folder)) {
        session.remove();
        return e;
    }
    return session;
}

Result<SessionFolder> SessionFolder::open(const std::filesystem::path& folder) {
    std::error_code ec;
    if (!std::filesystem::is_directory(folder, ec)) return Error{ErrorCode::FolderUnavailable, ec.value()};
    auto lock = takeLock(folder);
    if (!lock) return lock.error();
    SessionFolder session;
    session.path_ = folder;
    session.id_ = pathToUtf8(folder.filename());
    session.lock_ = std::move(lock).value();
    return session;
}

void SessionFolder::remove() noexcept {
    if (path_.empty()) return;
    try {
        lock_.reset();
        std::error_code ec;
        // Описание сеанса уходит последним. Если фрагмент держит антивирус или синхронизация, по нему видно, что
        // ролик уже собран, и findUnfinished повторит уборку.
        std::vector<std::filesystem::path> inside;
        for (std::filesystem::directory_iterator it(path_, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->path().filename() != RecoveryManifest::kFileName) inside.push_back(it->path());
        }
        bool left = false;
        for (const auto& item : inside) {
            std::filesystem::remove_all(item, ec);
            left = left || std::filesystem::exists(item, ec);
        }
        if (!left) std::filesystem::remove_all(path_, ec);
        left = std::filesystem::exists(path_, ec) || ec;  // диск не ответил — остаток считаем неубранным
        if (left) journal("record.cleanup", "left");
        // remove() убирает только пустую папку: чужие сеансы не задеваются.
        std::filesystem::remove(path_.parent_path(), ec);
        if (!sessions_.empty() && !left) (void)removeFromSessionIndex(sessions_, path_);
    } catch (...) {
        // Остаток на диске безопаснее, чем падение при уборке.
    }
    path_.clear();
}

}  // namespace sk::record
