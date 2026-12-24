#include "recovery.h"

#include <system_error>
#include <utility>

#include "../../core/files/save_paths.h"
#include "../encode/media_types.h"
#include "../encode/segments.h"
#include "../platform/journal.h"
#include "../platform/shell.h"
#include "finalize.h"
#include "session_store.h"
#include "support.h"

namespace sk {
namespace {

std::uint64_t folderBytes(const std::filesystem::path& folder) {
    std::uint64_t total = 0;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code entry;
        if (!it->is_regular_file(entry) || entry) continue;
        const auto size = it->file_size(entry);
        if (!entry) total += size;
    }
    return total;
}

// Кроме блокировки ничего нет. Сбой чтения пустотой не считается: рядом могут лежать фрагменты.
bool onlyLock(const std::filesystem::path& folder) {
    std::error_code ec;
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().filename() != record::SessionFolder::kLockName) return false;
    }
    return !ec;
}

bool inside(std::filesystem::path path, const std::filesystem::path& folder) {
    while (!path.empty()) {
        std::error_code ec;
        if (path == folder || std::filesystem::equivalent(path, folder, ec)) return true;
        auto parent = path.parent_path();
        if (parent == path) break;
        path = std::move(parent);
    }
    return false;
}

}  // namespace

std::vector<UnfinishedSession> findUnfinished(const std::filesystem::path& sessions) {
    std::vector<UnfinishedSession> found;
    (void)record::guarded(ErrorCode::FileFailed, [&]() -> Error {
        for (const auto& folder : record::readSessionIndex(sessions)) {
            std::error_code ec;
            const auto status = std::filesystem::status(folder, ec);
            if (status.type() == std::filesystem::file_type::not_found) {
                // Отключённый диск тоже «не найден»: строку убираем, только если корень на месте.
                if (std::filesystem::exists(folder.root_path(), ec)) {
                    (void)record::removeFromSessionIndex(sessions, folder);
                }
                continue;
            }
            auto held = record::SessionFolder::open(folder);
            if (!held) continue;  // занят работающим экземпляром или недоступен
            const auto manifest = loadManifest(folder);
            if (!manifest) {
                if (onlyLock(folder)) held.value().remove();  // от прошлой уборки осталась пустая папка
                continue;
            }
            if (manifest->state == ManifestState::Done) {
                held.value().remove();  // ролик на месте, а прошлую уборку оборвал занятый файл
                continue;               // строку перечня уберёт следующее чтение
            }
            found.push_back({folder, manifest.value(), folderBytes(folder)});
        }
        return {};
    });
    return found;
}

RecordResult recoverSession(const UnfinishedSession& session, const std::filesystem::path& targetFolder,
                            const std::function<void(float)>& progress) {
    RecordResult result;
    result.fragments = session.folder;
    record::noteSaved(result, session.manifest);  // остаётся верным, если до сборки не дойдёт
    const Error error = record::guarded(ErrorCode::MuxFailed, [&]() -> Error {
        const ComScope com;
        const MediaFoundationScope media;
        if (media.error()) return media.error();
        auto held = record::SessionFolder::open(session.folder);
        if (!held) return held.error();
        record::SessionFolder folder = std::move(held).value();
        const auto stored = loadManifest(folder.path());
        RecoveryManifest manifest = stored ? stored.value() : session.manifest;
        if (adoptUnlisted(folder.path(), manifest) > 0) journal("record.recovery", "adopted");
        // Сеанс, прерванный во время записи, мог потерять незакрытый фрагмент.
        const bool interrupted = manifest.state == ManifestState::Recording;
        // Папки сеансов, свою и соседние, после сборки удаляют целиком. Готовый ролик внутри пропал бы вместе с ними.
        const auto sessions = session.folder.parent_path();
        const auto target = inside(targetFolder, sessions) ? sessions.parent_path() : outsideRecovery(targetFolder);
        // Временный файл рядом с результатом: диск сеанса может быть тем самым, где кончилось место.
        result = record::finalizeSession({folder, std::move(manifest), target, target, progress});
        if (!result.error && interrupted) result.partial = true;
        return result.error;
    });
    result.error = error;
    if (error) journalError("record.recovery", error);
    else journal("record.recovery", "ok");
    return result;
}

Error discardSession(const UnfinishedSession& session, const std::filesystem::path& sessions) {
    return record::guarded(ErrorCode::FileFailed, [&]() -> Error {
        {
            const auto held = record::SessionFolder::open(session.folder);
            if (!held) return held.error();
        }
        if (const Error e = moveToRecycleBin(session.folder)) return e;
        std::error_code ec;
        std::filesystem::remove(session.folder.parent_path(), ec);
        return record::removeFromSessionIndex(sessions, session.folder);
    });
}

}  // namespace sk
