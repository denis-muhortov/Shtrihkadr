#include <cstdint>
#include <limits>

#include "../../src/core/files/disk_budget.h"
#include "../check.h"

using namespace sk;

TEST(disk_bitrate_reference_points) {
    CHECK_EQ(videoBitrate({1920, 1080}, 30, Quality::Standard), 8'000'000);
    CHECK_EQ(videoBitrate({1080, 1920}, 30, Quality::Standard), 8'000'000);
    CHECK(videoBitrate({1920, 1080}, 30, Quality::Economy) < 8'000'000);
    CHECK(videoBitrate({1920, 1080}, 30, Quality::High) > 8'000'000);
    CHECK(videoBitrate({1920, 1080}, 60, Quality::Standard) > 8'000'000);
    CHECK(videoBitrate({1920, 1080}, 60, Quality::Standard) <= 16'000'000);
    CHECK(videoBitrate({1280, 720}, 30, Quality::Standard) < 8'000'000);
}

TEST(disk_bitrate_is_bounded) {
    CHECK(videoBitrate({16, 16}, 30, Quality::Economy) >= 500'000);
    CHECK(videoBitrate({0, 0}, 30, Quality::Standard) >= 500'000);
    CHECK(videoBitrate({16384, 16384}, 60, Quality::High) <= 80'000'000);
}

TEST(disk_budget_matches_spec_minute) {
    const DiskBudget b = diskBudget({{1920, 1080}, 30, 8'000'000, 160'000});
    CHECK_EQ(b.bytesPerSecond, std::uint64_t{1'020'000});
    CHECK(b.reserve >= 100'000'000u);
}

TEST(disk_forecast_reserves_two_bytes_per_new_byte) {
    const DiskBudget b{1'000'000, 500'000'000};
    const DiskForecast empty = forecastDisk(2'500'000'000u, 0, b);
    CHECK_EQ(empty.secondsLeft, 1000);
    CHECK(empty.state == DiskState::Ok);
    // Уже записанные 400 МБ ещё раз понадобятся при сборке.
    CHECK_EQ(forecastDisk(2'500'000'000u, 400'000'000u, b).secondsLeft, 800);
}

TEST(disk_forecast_states) {
    const DiskBudget b{1'000'000, 500'000'000};
    const auto at = [&](std::uint64_t seconds) {
        return forecastDisk(b.reserve + seconds * 2 * b.bytesPerSecond, 0, b);
    };
    CHECK(at(180).state == DiskState::Ok);
    CHECK(at(179).state == DiskState::Low);
    CHECK(at(16).state == DiskState::Low);
    CHECK(at(15).state == DiskState::Critical);
    CHECK(at(0).state == DiskState::Critical);
}

TEST(disk_forecast_does_not_underflow) {
    const DiskBudget b{1'000'000, 500'000'000};
    CHECK_EQ(forecastDisk(100, 0, b).secondsLeft, 0);
    CHECK(forecastDisk(100, 0, b).state == DiskState::Critical);
    const std::uint64_t huge = std::numeric_limits<std::uint64_t>::max();
    CHECK_EQ(forecastDisk(1'000'000'000u, huge, b).secondsLeft, 0);
    CHECK(forecastDisk(huge, 0, b).secondsLeft > 0);
    CHECK(forecastDisk(huge, 0, {0, 0}).state == DiskState::Ok);
}
