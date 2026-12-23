#pragma once
#include <filesystem>
#include <functional>
#include <vector>

#include "../../core/files/recovery_manifest.h"
#include "recorder.h"

namespace sk {

struct UnfinishedSession {
    std::filesystem::path folder;    // папка фрагментов
    RecoveryManifest manifest;
    std::uint64_t bytes = 0;
};

// Перечень сеансов хранится в папке приложения, сами фрагменты — рядом с будущим MP4.
// Сеанс, который пишет работающий экземпляр, защищён блокировкой файла и не считается незавершённым.
std::vector<UnfinishedSession> findUnfinished(const std::filesystem::path& sessions);

// Собрать в targetFolder. Существующие файлы не перезаписываются; при неудаче фрагменты остаются.
RecordResult recoverSession(const UnfinishedSession& session, const std::filesystem::path& targetFolder,
                            const std::function<void(float)>& progress = {});
// Перенести фрагменты в корзину по явной команде пользователя.
Error discardSession(const UnfinishedSession& session, const std::filesystem::path& sessions);

}  // namespace sk
