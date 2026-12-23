#pragma once
#include <optional>
#include <string>
#include <vector>

#include "../base/json.h"
#include "../base/time.h"
#include "../geometry/geometry.h"

namespace sk {

// Один завершённый фрагмент. Файл самостоятельный: H.264 с опорным кадром в начале и AAC.
struct SegmentInfo {
    int index = 0;
    std::string file;                // только имя, без пути
    std::int64_t firstFrame = 0;     // номер первого видеокадра на шкале ролика
    std::int64_t frameCount = 0;
    std::int64_t firstAudioUnit = 0; // номер первого AAC-блока (1024 сэмпла) на шкале ролика
    std::int64_t audioUnitCount = 0;
    std::uint64_t bytes = 0;
    bool operator==(const SegmentInfo&) const = default;
};

enum class ManifestState : std::uint8_t { Recording, Assembling, Failed, Done };

// Список фрагментов сеанса. Сохраняется заново после каждого завершённого фрагмента:
// запись во временный файл и атомарная замена.
struct RecoveryManifest {
    static constexpr int kVersion = 1;
    static constexpr const char* kFileName = "session.json";

    std::string sessionId;
    std::string outputName;          // желаемое имя MP4, без пути
    SizeI frame;
    int fps = 30;
    bool hasAudio = true;
    ManifestState state = ManifestState::Recording;
    std::vector<SegmentInfo> segments;

    std::int64_t totalFrames() const;
    Ticks duration() const;
    Json toJson() const;
    // nullopt при повреждении, чужой версии, имени файла с путём или нарушенном порядке фрагментов.
    static std::optional<RecoveryManifest> fromJson(const Json& json);
    bool operator==(const RecoveryManifest&) const = default;
};

}  // namespace sk
