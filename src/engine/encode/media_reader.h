#pragma once
#include <filesystem>
#include <functional>
#include <vector>

#include "../../core/base/time.h"
#include "../../core/video/image.h"
#include "media_types.h"

namespace sk {

struct MediaInfo {
    SizeI frame;
    Ticks duration = 0;
    bool hasVideo = false;
    bool hasAudio = false;
};
Result<MediaInfo> readMediaInfo(const std::filesystem::path& file);

// Декодированный кадр ближе всего к моменту at (обложка, тесты).
Result<Image> readFrameAt(const std::filesystem::path& file, Ticks at);
// Последовательный проход всех кадров; visit возвращает false, чтобы остановиться.
Error readAllFrames(const std::filesystem::path& file, const std::function<bool(const Image&, Ticks)>& visit);
// Вся звуковая дорожка: стерео float 48 кГц.
Result<std::vector<float>> readAudio(const std::filesystem::path& file);

}  // namespace sk
