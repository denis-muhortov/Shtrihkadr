#include "../check.h"

#include "../../src/core/geometry/tip_place.h"

using namespace sk;

namespace {

constexpr RectI kWork{0, 0, 1920, 1040};
constexpr SizeI kTip{200, 30};

}  // namespace

TEST(tip_place_above_the_whole_card) {
    const RectI card{700, 900, 500, 60}, button{760, 912, 36, 36};
    CHECK(placeTip(button, card, kTip, kWork, 6) == (RectI{678, 864, 200, 30}));
}

TEST(tip_place_below_when_no_room_above) {
    const RectI card{700, 10, 500, 60}, button{760, 22, 36, 36};
    CHECK(placeTip(button, card, kTip, kWork, 6) == (RectI{678, 76, 200, 30}));
}

TEST(tip_place_stays_inside_work_area_horizontally) {
    const RectI left{4, 500, 36, 36}, right{1880, 500, 36, 36};
    CHECK(placeTip(left, left, kTip, kWork, 6) == (RectI{0, 464, 200, 30}));
    CHECK(placeTip(right, right, kTip, kWork, 6) == (RectI{1720, 464, 200, 30}));
    constexpr RectI second{-1920, -100, 1920, 1080};
    const RectI edge{-1916, -90, 36, 36};
    CHECK(placeTip(edge, edge, kTip, second, 6) == (RectI{-1920, -48, 200, 30}));
}

TEST(tip_place_falls_back_to_element_and_sides_without_covering_it) {
    // Карточка во всю высоту: над ней и под ней места нет, значит у самого элемента.
    const RectI tall{0, 0, 400, 1040}, button{100, 500, 36, 36};
    CHECK(placeTip(button, tall, kTip, kWork, 6) == (RectI{18, 464, 200, 30}));
    // Элемент во всю высоту: сбоку от него.
    const RectI column{100, 0, 36, 1040};
    CHECK(placeTip(column, column, kTip, kWork, 6) == (RectI{142, 505, 200, 30}));
    const RectI rightColumn{1884, 0, 36, 1040};
    CHECK(placeTip(rightColumn, rightColumn, kTip, kWork, 6) == (RectI{1678, 505, 200, 30}));
}

TEST(tip_place_beside_list_never_covers_it) {
    const RectI card{100, 100, 400, 360}, row{114, 160, 372, 52};
    CHECK(placeTipBeside(row, card, kTip, kWork, 6) == (RectI{506, 171, 200, 30}));
    // Список у правого края: подсказка слева.
    const RectI right{1500, 100, 400, 360}, rightRow{1514, 160, 372, 52};
    CHECK(placeTipBeside(rightRow, right, kTip, kWork, 6) == (RectI{1294, 171, 200, 30}));
    // Строка у нижнего края: подсказка остаётся на экране.
    const RectI low{100, 700, 400, 340}, lowRow{114, 1030, 372, 10};
    CHECK(placeTipBeside(lowRow, low, kTip, kWork, 6) == (RectI{506, 1010, 200, 30}));
    CHECK(!placeTipBeside(row, {100, 100, 1700, 360}, kTip, kWork, 6));
}
