#include "../check.h"

#include "../../src/core/session/timeline.h"

using namespace sk;

namespace {
constexpr Ticks sec(double s) { return static_cast<Ticks>(s * static_cast<double>(kTicksPerSecond)); }
}

TEST(timeline_pause_is_cut_out) {  // A06: 10 с + пауза 20 с + 10 с = 20 с
    Timeline t;
    CHECK(!t.started());
    CHECK(!t.toMedia(sec(100)));
    CHECK_EQ(t.duration(sec(100)), 0);
    t.start(sec(100));
    CHECK(t.running());
    t.pause(sec(110));
    CHECK(!t.running());
    CHECK_EQ(t.duration(sec(125)), sec(10));
    t.resume(sec(130));
    t.stop(sec(140));
    CHECK_EQ(t.duration(sec(500)), sec(20));
    CHECK(!t.running());
}

TEST(timeline_media_time_is_continuous_across_pause) {
    Timeline t;
    t.start(sec(100));
    t.pause(sec(110));
    t.resume(sec(130));
    CHECK(t.toMedia(sec(100)) == std::optional<Ticks>(0));
    CHECK(t.toMedia(sec(110) - 1) == std::optional<Ticks>(sec(10) - 1));
    CHECK(!t.toMedia(sec(110)));
    CHECK(!t.toMedia(sec(120)));
    CHECK(t.toMedia(sec(130)) == std::optional<Ticks>(sec(10)));
    CHECK(!t.toMedia(sec(99)));
}

TEST(timeline_late_timestamps_keep_their_time) {
    Timeline t;
    t.start(0);
    t.pause(sec(5));
    CHECK(t.toMedia(sec(4.5)) == std::optional<Ticks>(sec(4.5)));
    t.resume(sec(8));
    t.stop(sec(10));
    CHECK(t.toMedia(sec(4.5)) == std::optional<Ticks>(sec(4.5)));
    CHECK(t.toMedia(sec(9)) == std::optional<Ticks>(sec(6)));
    CHECK(!t.toMedia(sec(10)));
    CHECK(!t.toMedia(sec(11)));
}

TEST(timeline_repeated_commands_are_ignored) {
    Timeline t;
    t.pause(sec(1));
    t.resume(sec(1));
    t.stop(sec(1));
    CHECK(!t.started());
    t.start(sec(2));
    t.start(sec(3));
    t.resume(sec(3));
    t.pause(sec(4));
    t.pause(sec(6));
    CHECK_EQ(t.duration(sec(9)), sec(2));
    CHECK_EQ(t.spans().size(), 1u);
}

TEST(timeline_stop_on_pause_keeps_recorded_part) {
    Timeline t;
    t.start(0);
    t.pause(sec(10));
    t.stop(sec(30));
    t.resume(sec(40));
    CHECK(!t.running());
    CHECK_EQ(t.duration(sec(50)), sec(10));
    CHECK(!t.toMedia(sec(45)));
}

TEST(timeline_frame_pacer_counts_skipped_frames) {
    FramePacer p(30);
    CHECK(!p.poll(-1));
    auto d = p.poll(0);
    REQUIRE(d.has_value());
    CHECK_EQ(d->frame, 0);
    CHECK(!p.poll(frameToTicks(1, 30) - 1));
    d = p.poll(frameToTicks(1, 30));
    REQUIRE(d.has_value());
    CHECK_EQ(d->frame, 1);
    CHECK_EQ(d->skipped, 0);
    d = p.poll(frameToTicks(5, 30) + 3);
    REQUIRE(d.has_value());
    CHECK_EQ(d->frame, 5);
    CHECK_EQ(d->skipped, 3);
    CHECK_EQ(p.nextDue(), frameToTicks(6, 30));
    CHECK_EQ(p.produced(), 3);
    CHECK_EQ(p.skipped(), 3);
}

TEST(timeline_frame_pacer_has_no_accumulated_error) {
    FramePacer p(30);
    for (std::int64_t i = 0; i < 30 * 7200; ++i) {
        const auto d = p.poll(frameToTicks(i, 30));
        if (!d || d->frame != i || d->skipped != 0) { CHECK(false); return; }
    }
    CHECK_EQ(p.nextDue(), 7200 * kTicksPerSecond);
}

TEST(timeline_duration_format) {
    CHECK_EQ(formatDuration(0), std::string("00:00"));
    CHECK_EQ(formatDuration(sec(65.9)), std::string("01:05"));
    CHECK_EQ(formatDuration(sec(3599)), std::string("59:59"));
    CHECK_EQ(formatDuration(sec(3600)), std::string("1:00:00"));
    CHECK_EQ(formatDuration(sec(36'125)), std::string("10:02:05"));
    CHECK_EQ(formatDuration(-sec(5)), std::string("00:00"));
}
