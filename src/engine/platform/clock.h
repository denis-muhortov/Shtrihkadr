#pragma once
#include "../../core/base/time.h"
#include "../../core/files/naming.h"

namespace sk {

Ticks now();                         // QPC в интервалах по 100 нс, та же шкала, что у WGC и WASAPI
LocalDateTime localDateTime();
std::int64_t unixTime();

}  // namespace sk
