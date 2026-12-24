#include "../check.h"

#include <climits>
#include <cstdint>
#include <vector>

#include "../../src/core/privacy/masks.h"

using namespace sk;

namespace {
MaskSet setOf(std::vector<RectI> rects, SizeI source) {
    MaskSet set;
    std::uint32_t id = 1;
    for (const auto& r : rects) set.masks.push_back({id++, MaskKind::Plate, r});
    set.verified = {source, 96, Rotation::Deg0};
    set.revision = 1;
    return set;
}
std::uint32_t pixelAt(const std::vector<std::uint8_t>& buf, int stride, int x, int y) {
    const std::uint8_t* p = buf.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride) +
                            static_cast<std::size_t>(x) * 4;
    return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 |
           static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24;
}
}  // namespace

TEST(masks_frame_permitted_only_for_verified_geometry) {
    const GeometryKey frame{{800, 600}, 96, Rotation::Deg0};
    CHECK(framePermitted(MaskSet{}, frame));
    const MaskSet set = setOf({{10, 10, 20, 20}}, {800, 600});
    CHECK(framePermitted(set, frame));
    CHECK(!framePermitted(set, {{801, 600}, 96, Rotation::Deg0}));
    CHECK(!framePermitted(set, {{800, 600}, 144, Rotation::Deg0}));
    CHECK(!framePermitted(set, {{800, 600}, 96, Rotation::Deg180}));
}

TEST(masks_plate_has_margin_and_is_clipped) {
    CHECK(plateRect({1, MaskKind::Plate, {10, 10, 20, 20}}, {800, 600}) == (RectI{8, 8, 24, 24}));
    CHECK(plateRect({1, MaskKind::Plate, {0, 590, 20, 10}}, {800, 600}) == (RectI{0, 588, 22, 12}));
    CHECK(plateRect({1, MaskKind::Plate, {900, 10, 20, 20}}, {800, 600}) == RectI{});
    CHECK(plateRect({1, MaskKind::Plate, {10, 10, 0, 20}}, {800, 600}) == RectI{});
    const Mask huge{1, MaskKind::Plate, {-5, -5, INT_MAX, INT_MAX}};
    CHECK(plateRect(huge, {800, 600}) == (RectI{0, 0, 800, 600}));
}

TEST(masks_plate_in_output_rounds_outward) {
    // 2560x1440 → 1920x1080: плашка [8,32) по x даёт [6,24); [9,31) → [6.75,23.25) → [6,24).
    const Mask m{1, MaskKind::Plate, {11, 11, 18, 18}};
    CHECK(plateInOutput(m, {2560, 1440}, {0, 0, 1920, 1080}) == (RectI{6, 6, 18, 18}));
    CHECK(plateInOutput(m, {2560, 1440}, {100, 50, 1920, 1080}) == (RectI{106, 56, 18, 18}));
    const Mask off{1, MaskKind::Plate, {5000, 0, 10, 10}};
    CHECK(plateInOutput(off, {2560, 1440}, {0, 0, 1920, 1080}) == RectI{});
    CHECK(plateInOutput(m, {0, 0}, {0, 0, 1920, 1080}) == RectI{});
}

TEST(masks_plate_in_output_never_uncovers_or_leaves_content) {
    const SizeI sources[] = {{2560, 1440}, {801, 601}, {333, 1999}, {3440, 1440}};
    const RectI contents[] = {{0, 0, 1920, 1080}, {13, 7, 640, 361}, {0, 0, 179, 1079}, {5, 0, 333, 139}};
    for (const SizeI source : sources) {
        for (const RectI content : contents) {
            for (int i = 0; i < 60; ++i) {
                const Mask m{1, MaskKind::Plate,
                             {(i * 97) % source.w - 3, (i * 53) % source.h - 3, 1 + i * 7, 1 + i * 5}};
                const RectI src = plateRect(m, source);
                const RectI out = plateInOutput(m, source, content);
                if (src.empty()) { CHECK(out.empty()); continue; }
                CHECK(content.contains(out));
                const double sx = static_cast<double>(content.w) / source.w;
                const double sy = static_cast<double>(content.h) / source.h;
                CHECK(out.x <= content.x + src.x * sx + 1e-9);
                CHECK(out.y <= content.y + src.y * sy + 1e-9);
                CHECK(out.right() >= content.x + src.right() * sx - 1e-9);
                CHECK(out.bottom() >= content.y + src.bottom() * sy - 1e-9);
            }
        }
    }
}

TEST(masks_enforce_plates_is_safe_outside_frame) {
    const SizeI frame{16, 8};
    const int stride = 16 * 4 + 12;
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(stride) * 8 + 64, 0x55);
    std::uint8_t* bgra = buf.data() + 32;
    enforcePlates(bgra, stride, frame,
                  {{-10, -10, 12, 12}, {14, 6, 100, 100}, {4, 2, 3, 2}, {INT_MAX - 1, 0, 100, 100},
                   {0, INT_MIN, 4, 4}, {8, 0, -4, 4}, {INT_MIN, INT_MIN, INT_MAX, INT_MAX}});
    const std::vector<std::uint8_t> view(buf.begin() + 32, buf.end() - 32);
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 16; ++x) {
            const bool covered = (x < 2 && y < 2) || (x >= 14 && y >= 6) || (x >= 4 && x < 7 && y >= 2 && y < 4);
            CHECK_EQ(pixelAt(view, stride, x, y), covered ? kPlateColor : 0x55555555u);
        }
        for (int i = 16 * 4; i < stride; ++i) CHECK_EQ(int(view[static_cast<std::size_t>(y * stride + i)]), 0x55);
    }
    for (int i = 0; i < 32; ++i) {
        CHECK_EQ(int(buf[static_cast<std::size_t>(i)]), 0x55);
        CHECK_EQ(int(buf[buf.size() - 1 - static_cast<std::size_t>(i)]), 0x55);
    }
}

TEST(masks_editor_keeps_protection_until_apply) {
    const GeometryKey geometry{{800, 600}, 144, Rotation::Deg0};
    MaskSet initial = setOf({{10, 10, 20, 20}}, {640, 480});
    MaskEditor editor(initial, geometry);
    CHECK(!editor.changed());
    const auto id = editor.add(MaskKind::Blur, {790, 590, 100, 100});
    CHECK(id != 0);
    CHECK(id != 1u);
    CHECK_EQ(editor.draft().size(), 2u);
    CHECK(editor.draft().back().rect == (RectI{790, 590, 10, 10}));
    CHECK(editor.changed());
    CHECK(editor.effective() == initial);
    CHECK_EQ(editor.add(MaskKind::Plate, {900, 900, 10, 10}), 0u);
    CHECK_EQ(editor.add(MaskKind::Plate, {10, 10, 0, 10}), 0u);
    const MaskSet applied = editor.apply();
    CHECK_EQ(applied.masks.size(), 2u);
    CHECK(applied.verified == geometry);
    CHECK_EQ(applied.revision, 2u);
    CHECK(editor.effective() == applied);
    CHECK(!editor.changed());
}

TEST(masks_editor_update_remove_and_hit_test) {
    MaskEditor editor(MaskSet{}, {{100, 100}, 96, Rotation::Deg0});
    const auto a = editor.add(MaskKind::Plate, {10, 10, 30, 30});
    const auto b = editor.add(MaskKind::Plate, {20, 20, 30, 30});
    CHECK(editor.hitTest({25, 25}) == b);
    CHECK(editor.hitTest({12, 12}) == a);
    CHECK(!editor.hitTest({90, 90}));
    CHECK(editor.update(a, {60, 60, 10, 10}));
    CHECK(!editor.update(a, {200, 200, 10, 10}));
    CHECK(!editor.update(999, {1, 1, 10, 10}));
    CHECK(editor.draft().front().rect == (RectI{60, 60, 10, 10}));
    CHECK(editor.setKind(b, MaskKind::Pixelate));
    CHECK(!editor.setKind(999, MaskKind::Pixelate));
    CHECK(editor.remove(a));
    CHECK(!editor.remove(a));
    editor.removeAll();
    CHECK(editor.draft().empty());
    const MaskSet applied = editor.apply();
    CHECK(!applied.active());
}

TEST(masks_shot_without_masks_or_current_frame_exports_now) {
    const VideoOrigin video{VideoOrigin::Kind::Window, 0, {}};
    const ShotOrigin window{ShotOrigin::Kind::Window, 0, {}};
    CHECK(decideShot(MaskSet{}, video, window).rule == ShotRule::ExportNow);
    const MaskSet set = setOf({{1, 1, 10, 10}}, {800, 600});
    const auto current = decideShot(set, video, {ShotOrigin::Kind::CurrentFrame, 0, {}});
    CHECK(current.rule == ShotRule::ExportNow);
    CHECK(current.masks.empty());
}

TEST(masks_shot_same_monitor_transfers_intersection) {
    const VideoOrigin video{VideoOrigin::Kind::Region, 7, {100, 200, 800, 600}};
    const MaskSet set = setOf({{10, 20, 50, 40}, {700, 500, 50, 50}}, {800, 600});
    const auto full = decideShot(set, video, {ShotOrigin::Kind::Monitor, 7, {0, 0, 1920, 1080}});
    CHECK(full.rule == ShotRule::ReviewWithMasks);
    REQUIRE(full.masks.size() == 2);
    CHECK(full.masks[0].rect == (RectI{110, 220, 50, 40}));
    CHECK(full.masks[1].rect == (RectI{800, 700, 50, 50}));
    const auto part = decideShot(set, video, {ShotOrigin::Kind::Region, 7, {130, 230, 200, 200}});
    REQUIRE(part.masks.size() == 1);
    CHECK(part.masks[0].rect == (RectI{0, 0, 30, 30}));
    const auto none = decideShot(set, video, {ShotOrigin::Kind::Region, 7, {1500, 0, 100, 100}});
    CHECK(none.rule == ShotRule::ReviewWithMasks);
    CHECK(none.masks.empty());
}

TEST(masks_shot_keeps_margin_of_neighbouring_plate) {
    const VideoOrigin video{VideoOrigin::Kind::Monitor, 1, {0, 0, 1920, 1080}};
    const MaskSet set = setOf({{100, 100, 50, 50}}, {1920, 1080});
    // Сама маска левее снимка на пиксель, но её запас в снимок заходит.
    const auto shot = decideShot(set, video, {ShotOrigin::Kind::Region, 1, {151, 100, 100, 100}});
    REQUIRE(shot.masks.size() == 1);
    CHECK(plateRect(shot.masks[0], {100, 100}).contains(RectI{0, 0, 1, 50}));
}

TEST(masks_shot_ambiguous_binding_requires_review) {
    const MaskSet set = setOf({{10, 10, 20, 20}}, {1920, 1080});
    const VideoOrigin monitor{VideoOrigin::Kind::Monitor, 1, {0, 0, 1920, 1080}};
    const VideoOrigin window{VideoOrigin::Kind::Window, 0, {}};
    const ShotOrigin same{ShotOrigin::Kind::Monitor, 1, {0, 0, 1920, 1080}};
    const ShotOrigin other{ShotOrigin::Kind::Monitor, 2, {0, 0, 1920, 1080}};
    const ShotOrigin shotWindow{ShotOrigin::Kind::Window, 0, {}};
    const ShotDecision cases[] = {
        decideShot(set, window, same), decideShot(set, monitor, other), decideShot(set, monitor, shotWindow),
        decideShot(set, window, shotWindow), decideShot(set, VideoOrigin{}, same),
        // Видео сменило размер после проверки масок: переносить их нельзя.
        decideShot(set, {VideoOrigin::Kind::Monitor, 1, {0, 0, 1280, 720}}, same),
        // Размер прежний, но сменился масштаб или ориентация.
        decideShot(set, {VideoOrigin::Kind::Monitor, 1, {0, 0, 1920, 1080}, {{1920, 1080}, 144}}, same),
        decideShot(set, {VideoOrigin::Kind::Monitor, 1, {0, 0, 1920, 1080}, {{1920, 1080}, 96, Rotation::Deg180}}, same)};
    for (const auto& d : cases) {
        CHECK(d.rule == ShotRule::ReviewFromScratch);
        CHECK(d.masks.empty());
    }
}

TEST(masks_new_rect_is_centred_and_shifted) {
    const RectI visible{100, 200, 800, 600};
    CHECK(newMaskRect(visible, 0) == (RectI{400, 350, 200, 60}));
    CHECK(newMaskRect(visible, 1) == (RectI{400, 418, 200, 60}));
    CHECK(newMaskRect(visible, 5) == newMaskRect(visible, 0));
    // Крошечная видимая часть: участок не выходит за неё и не вырождается.
    const RectI tiny{0, 0, 3, 10};
    for (std::size_t n = 0; n < 5; ++n) {
        const RectI rect = newMaskRect(tiny, n);
        CHECK(!rect.empty());
        CHECK(tiny.contains(rect));
    }
}

TEST(masks_step_cycles_both_ways) {
    const std::vector<Mask> masks = setOf({{0, 0, 5, 5}, {10, 0, 5, 5}, {20, 0, 5, 5}}, {100, 100}).masks;
    CHECK(stepMask(masks, 0, 1) == 1u);
    CHECK(stepMask(masks, 0, -1) == 3u);
    CHECK(stepMask(masks, 1, 1) == 2u);
    CHECK(stepMask(masks, 3, 1) == 1u);
    CHECK(stepMask(masks, 1, -1) == 3u);
    CHECK(stepMask(masks, 77, 1) == 1u);  // выбранный уже удалён
    CHECK(stepMask({}, 0, 1) == 0u);
}
