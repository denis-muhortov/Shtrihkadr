#pragma once
// Короткие ожидания без округления: Sleep при обычной точности таймера Windows длится до 15,6 мс,
// а на весь кадр при 60 кадрах/с есть 16,7 мс.
#include "../../core/base/time.h"
#include "win.h"

namespace sk {

UniqueEvent makePreciseTimer();
bool armTimer(const UniqueEvent& timer, Ticks duration);  // сработает один раз через duration

void preciseSleep(Ticks duration);  // точность около 0,5 мс

}  // namespace sk
