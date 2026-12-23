#include <string>

#include "../../src/core/files/history.h"
#include "../check.h"

using namespace sk;

static HistoryItem item(const std::string& path, MediaKind kind = MediaKind::Video) {
    return {kind, path, 1'766'000'000, kind == MediaKind::Video ? 61'000 : 0, 1920, 1080, 123456};
}

TEST(history_keeps_twenty_newest_first) {
    History h;
    for (int i = 0; i < 25; ++i) h.add(item("f" + std::to_string(i)));
    CHECK_EQ(h.size(), History::kLimit);
    const auto all = h.list(HistoryFilter::All);
    CHECK_EQ(all.front().path, std::string("f24"));
    CHECK_EQ(all.back().path, std::string("f5"));
}

TEST(history_repeated_path_moves_to_top) {
    History h;
    h.add(item("a"));
    h.add(item("b"));
    h.add(item("a", MediaKind::Shot));
    CHECK_EQ(h.size(), std::size_t{2});
    CHECK_EQ(h.list(HistoryFilter::All)[0].path, std::string("a"));
    CHECK(h.list(HistoryFilter::All)[0].kind == MediaKind::Shot);
    h.add(item(""));
    CHECK_EQ(h.size(), std::size_t{2});
}

TEST(history_filter_remove_relocate_clear) {
    History h;
    h.add(item("v", MediaKind::Video));
    h.add(item("s", MediaKind::Shot));
    CHECK_EQ(h.list(HistoryFilter::Videos).size(), std::size_t{1});
    CHECK_EQ(h.list(HistoryFilter::Shots)[0].path, std::string("s"));
    CHECK(!h.relocate("нет", "x"));
    CHECK(!h.relocate("v", ""));
    CHECK(h.relocate("v", "v2"));
    CHECK_EQ(h.list(HistoryFilter::Videos)[0].path, std::string("v2"));
    CHECK(h.relocate("v2", "v2"));
    CHECK(h.relocate("v2", "s"));  // место уже занято строкой «s»: дубля не остаётся
    CHECK_EQ(h.size(), std::size_t{1});
    CHECK(h.list(HistoryFilter::All)[0].kind == MediaKind::Video);
    CHECK(!h.remove("v2"));
    CHECK(h.remove("s"));
    CHECK_EQ(h.size(), std::size_t{0});
    h.add(item("x"));
    h.clear();
    CHECK_EQ(h.size(), std::size_t{0});
}

TEST(history_json_round_trip) {
    History h;
    h.add(item("C:\\Видео\\a.mp4"));
    h.add(item("b.png", MediaKind::Shot));
    const auto parsed = Json::parse(h.toJson().dump());
    REQUIRE(parsed.has_value());
    const History back = History::fromJson(*parsed);
    CHECK(back.list(HistoryFilter::All) == h.list(HistoryFilter::All));
}

TEST(history_skips_damaged_rows) {
    const auto json = Json::parse(
        R"({"items":[5,null,{"kind":"video"},{"kind":"gif","path":"g"},{"kind":"shot","path":7},)"
        R"({"kind":"video","path":"ok","bytes":-5,"width":"x"},{"kind":"shot","path":"ok"},{"kind":"shot","path":"two"}]})");
    REQUIRE(json.has_value());
    const History h = History::fromJson(*json);
    REQUIRE(h.size() == 2u);
    CHECK_EQ(h.list(HistoryFilter::All)[0].path, std::string("ok"));
    CHECK_EQ(h.list(HistoryFilter::All)[0].bytes, std::uint64_t{0});
    CHECK_EQ(h.list(HistoryFilter::All)[1].path, std::string("two"));
    CHECK_EQ(History::fromJson(Json("мусор")).size(), std::size_t{0});
}
