#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>

#include "../../core/base/error.h"
#include "../encode/encoders.h"

namespace sk {

// Подмена внешних условий в тестах: нехватка места, отказ сборки, вид кодировщика.
// В приложении все поля пусты.
struct RecorderHooks {
    std::function<std::optional<std::uint64_t>(const std::filesystem::path&)> freeSpace;
    std::function<Error()> beforeAssemble;
    std::optional<EncoderKind> encoder;
};
RecorderHooks& recorderHooks();

}  // namespace sk
