#include "../check.h"

#include "../../src/core/geometry/geometry.h"

using namespace sk;

TEST(geometry_intersect_and_from_points) {
    CHECK(intersect({0, 0, 10, 10}, {5, 5, 10, 10}) == (RectI{5, 5, 5, 5}));
    CHECK(intersect({0, 0, 10, 10}, {10, 0, 10, 10}) == RectI{});  // касание — не пересечение
    CHECK(intersect({0, 0, 10, 10}, {20, 20, 5, 5}) == RectI{});
    CHECK(intersect({0, 0, -5, 10}, {-10, 0, 20, 20}) == RectI{});
    CHECK(fromPoints({10, 20}, {4, 2}) == (RectI{4, 2, 6, 18}));
    CHECK(fromPoints({-5, -5}, {5, 5}) == (RectI{-5, -5, 10, 10}));
}

TEST(geometry_output_fit1080_landscape_and_portrait) {
    const auto same = computeOutput({1920, 1080}, SizeProfile::Fit1080);
    CHECK(same.frame == (SizeI{1920, 1080}));
    CHECK(same.content == (RectI{0, 0, 1920, 1080}));
    CHECK(computeOutput({2560, 1440}, SizeProfile::Fit1080).frame == (SizeI{1920, 1080}));
    CHECK(computeOutput({1440, 2560}, SizeProfile::Fit1080).frame == (SizeI{1080, 1920}));
    const auto wide = computeOutput({3440, 1440}, SizeProfile::Fit1080);
    CHECK(wide.frame == (SizeI{1920, 804}));
    CHECK(wide.content == (RectI{0, 0, 1920, 804}));
}

TEST(geometry_output_never_upscales_and_pads_odd_sides) {
    const auto small = computeOutput({801, 601}, SizeProfile::Fit1080);
    CHECK(small.content == (RectI{0, 0, 801, 601}));
    CHECK(small.frame == (SizeI{802, 602}));
    const auto source = computeOutput({3839, 2161}, SizeProfile::Source);
    CHECK(source.content == (RectI{0, 0, 3839, 2161}));
    CHECK(source.frame == (SizeI{3840, 2162}));
    const auto one = computeOutput({1, 1}, SizeProfile::Source);
    CHECK(one.frame == (SizeI{2, 2}));
    CHECK(computeOutput({0, 100}, SizeProfile::Fit1080).frame.empty());
}

TEST(geometry_fit_inside_centers_without_upscaling) {
    CHECK(fitInside({800, 600}, {1920, 1080}) == (RectI{560, 240, 800, 600}));
    CHECK(fitInside({3840, 2160}, {1920, 1080}) == (RectI{0, 0, 1920, 1080}));
    CHECK(fitInside({1000, 2000}, {1920, 1080}) == (RectI{690, 0, 540, 1080}));
    CHECK(fitInside({0, 0}, {1920, 1080}) == RectI{});
}

TEST(geometry_logical_physical_conversion) {
    CHECK_EQ(toPhysical(800, 144), 1200);
    CHECK_EQ(toPhysical(3, 120), 4);  // 3.75 → 4
    CHECK_EQ(toPhysical(-3, 120), -4);
    CHECK_NEAR(toLogical(1200, 144), 800.0, 1e-9);
    CHECK_NEAR(toLogical(100, 96), 100.0, 1e-9);
}
