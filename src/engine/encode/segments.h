#pragma once
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../../core/files/recovery_manifest.h"
#include "media_types.h"

namespace sk {

// Пишет готовые пакеты в самостоятельные MP4-фрагменты и ведёт список завершённых.
// Новый фрагмент начинается на опорном кадре не раньше, чем через targetTicks после предыдущего.
// Пакеты звука раскладываются по времени: блок до границы уходит в старый фрагмент, даже если пришёл
// после первого кадра нового. Список обновляется только после успешного закрытия файла.
class SegmentWriter {
public:
    static constexpr Ticks kTarget = 5 * kTicksPerSecond;

    static Result<std::unique_ptr<SegmentWriter>> create(const std::filesystem::path& folder,
                                                         RecoveryManifest manifest, const AudioFormat& audio);
    virtual ~SegmentWriter() = default;  // незавершённый файл остаётся без записи в списке

    // Нужен ли опорный кадр для кадра с этим номером.
    virtual bool wantsKey(std::int64_t frame) const = 0;
    virtual Error write(VideoPacket packet, const VideoFormat& format) = 0;
    virtual Error write(AudioPacket packet) = 0;
    virtual Error finish() = 0;
    virtual Error error() const = 0;  // отказ фоновой записи виден и без новых пакетов
    virtual std::uint64_t bytesWritten() const = 0;
    virtual RecoveryManifest manifest() const = 0;  // полный — после finish()
};

std::string segmentFileName(int index);  // seg-00001.mp4

Error saveManifest(const std::filesystem::path& folder, const RecoveryManifest& manifest);
Result<RecoveryManifest> loadManifest(const std::filesystem::path& folder);

// Собрать единый MP4 без перекодирования во временный файл output. progress: 0..1.
// Отсутствующий или повреждённый последний фрагмент пропускается, остальные обязательны по порядку:
// при разрыве в середине собирается непрерывное начало, и это отмечается в partial.
struct AssembleReport {
    Ticks duration = 0;
    std::uint64_t bytes = 0;
    int segmentsUsed = 0;
    bool partial = false;
};
Result<AssembleReport> assemble(const std::filesystem::path& folder, const RecoveryManifest& manifest,
                                const std::filesystem::path& output,
                                const std::function<void(float)>& progress = {});

// Дополнить список закрытыми фрагментами, которые не успели в него попасть. Возвращает их число.
int adoptUnlisted(const std::filesystem::path& folder, RecoveryManifest& manifest);

// Открыть готовый файл, сверить длительность, декодировать начало, середину и конец обеих дорожек.
Error verifyMp4(const std::filesystem::path& file, Ticks expectedDuration, SizeI frame);

}  // namespace sk
