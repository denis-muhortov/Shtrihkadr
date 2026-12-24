#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>

#include "../../core/base/error.h"
#include "../encode/encoders.h"

namespace sk {

// Подмена внешних условий в тестах: нехватка места, отказ сборки или захвата, вид кодировщика.
// В приложении все поля пусты; только вид кодировщика можно задать переменной SK_ENCODER ради замеров.
struct RecorderHooks {
    std::function<std::optional<std::uint64_t>(const std::filesystem::path&)> freeSpace;
    std::function<Error()> beforeAssemble;
    std::optional<EncoderKind> encoder;
    std::function<Error()> captureFailure;  // спрашивается при обходе источника: ошибка — захват отказал
    std::function<Error()> beforeReopen;    // ошибка — повторное открытие источника не удалось
};
RecorderHooks& recorderHooks();

}  // namespace sk
