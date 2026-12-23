#pragma once
#include <cstdint>

namespace sk::picker {

// Tabs — выбор источника видео; Monitor и Window — разовый выбор для снимка.
enum class Mode : std::uint8_t { Tabs, Monitor, Window };
enum class Tab : std::uint8_t { Screen, Window, Region };

}  // namespace sk::picker
