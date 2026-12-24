// Короткие ожидания потоков записи и сводка по шагам для журнала.
#include "../../src/engine/platform/win.h"  // первым: NOMINMAX до системных заголовков

#include <cstdio>

#include "../../src/engine/platform/clock.h"
#include "../../src/engine/platform/precise_wait.h"
#include "../../src/engine/record/pipe_meter.h"
#include "../check.h"

using namespace sk;

TEST(precise_sleep_is_not_rounded_to_timer_tick) {
    constexpr int kCount = 40;
    const Ticks began = now();
    for (int i = 0; i < kCount; ++i) preciseSleep(kTicksPerMs / 2);
    const Ticks average = (now() - began) / kCount;
    std::printf("      ожидание 0,5 мс длится в среднем %.2f мс\n", static_cast<double>(average) / kTicksPerMs);
    CHECK(average >= kTicksPerMs / 4);
    CHECK(average < 5 * kTicksPerMs);  // обычный Sleep(1) дал бы около 15,6 мс
}

TEST(pipe_meter_reports_one_period) {
    record::PipeMeter meter;
    CHECK_EQ(meter.take(), "late=0 busy=0 compose=0 encode=0");
    meter.skipped(3, record::SkipCause::Late);
    meter.skipped(2, record::SkipCause::Busy);
    meter.composed(10 * kTicksPerMs);
    meter.composed(20 * kTicksPerMs);
    meter.encoded(8 * kTicksPerMs);
    CHECK_EQ(meter.take(), "late=3 busy=2 compose=15 encode=8");
    CHECK_EQ(meter.take(), "late=0 busy=0 compose=0 encode=0");
}
