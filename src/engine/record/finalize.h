#pragma once
// Сборка фрагментов в проверенный MP4. Общая для остановки записи и восстановления.
#include <filesystem>
#include <functional>

#include "../../core/files/recovery_manifest.h"
#include "recorder.h"
#include "session_store.h"

namespace sk::record {

struct FinalizeJob {
    SessionFolder& folder;                 // удаляется, только если в MP4 вошли все фрагменты
    RecoveryManifest manifest;
    std::filesystem::path target;          // куда положить MP4
    std::filesystem::path scratch;         // где собирать временный файл
    std::function<void(float)> progress;
};

// Заполняет error, file, fragments, savedFragments, savedDuration, duration, bytes, frame, partial и cover.
RecordResult finalizeSession(FinalizeJob job) noexcept;

// Сколько записанного остаётся в папке фрагментов, когда она не удаляется.
void noteSaved(RecordResult& result, const RecoveryManifest& manifest);

}  // namespace sk::record
