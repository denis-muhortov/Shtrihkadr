#pragma once
#include <cstdint>
#include <vector>

#include "../../core/files/disk_budget.h"
#include "../platform/win.h"

namespace sk {

inline constexpr int kAacFrame = 1024;  // сэмплов в одном блоке AAC

// Описание потоков для записи в MP4 без перекодирования.
struct VideoFormat {
    SizeI frame;
    int fps = 30;
    int bitrate = 0;
    std::vector<std::uint8_t> parameterSets;  // SPS/PPS в Annex B
};
struct AudioFormat {
    int bitrate = 160'000;
    std::vector<std::uint8_t> userData;       // MF_MT_USER_DATA от кодировщика AAC
};

// Готовый кадр H.264: номер на шкале ролика определяет время, пропуски номеров допустимы.
struct VideoPacket {
    std::int64_t frame = 0;
    bool key = false;
    std::vector<std::uint8_t> data;
};
struct AudioPacket {
    std::int64_t unit = 0;  // время = unit * 1024 / 48000
    std::vector<std::uint8_t> data;
};

// Media Foundation загружается лениво: на Windows N без Media Feature Pack возвращает MediaMissing
// вместо отказа при запуске программы.
Error startMediaFoundation();
class MediaFoundationScope {
public:
    MediaFoundationScope() : error_(startMediaFoundation()) {}
    ~MediaFoundationScope();
    const Error& error() const { return error_; }
private:
    Error error_;
};

}  // namespace sk
