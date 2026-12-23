#include <clocale>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

#include "../../src/core/base/json.h"
#include "../check.h"

using namespace sk;

static std::string nested(int depth) {
    return std::string(static_cast<std::size_t>(depth), '[') + std::string(static_cast<std::size_t>(depth), ']');
}

TEST(json_parses_values_and_types) {
    const auto doc = Json::parse(R"( {"a":true,"b":-12,"c":2.5,"d":"x","e":[1,null],"f":{}} )");
    REQUIRE(doc.has_value());
    CHECK_EQ((*doc)["a"].asBool(), true);
    CHECK_EQ((*doc)["b"].asInt(), -12);
    CHECK_NEAR((*doc)["c"].asDouble(), 2.5, 0);
    CHECK_EQ((*doc)["d"].asString(), std::string("x"));
    CHECK_EQ((*doc)["e"].asArray().size(), std::size_t{2});
    CHECK((*doc)["e"].asArray()[1].isNull());
    CHECK((*doc)["f"].isObject());
    CHECK((*doc)["missing"].isNull());
    CHECK((*doc)["missing"]["deeper"].isNull());
}

TEST(json_fallbacks_on_wrong_type) {
    const Json text("строка");
    CHECK_EQ(text.asInt(7), 7);
    CHECK_EQ(text.asBool(true), true);
    CHECK_NEAR(text.asDouble(1.5), 1.5, 0);
    CHECK_EQ(Json(5).asString("нет"), std::string("нет"));
    CHECK(text.asArray().empty());
    CHECK(text.asObject().empty());
    CHECK(text["k"].isNull());
    CHECK_EQ(Json(2.6).asInt(), 3);
    CHECK_EQ(Json(-2.6).asInt(), -3);
    CHECK_EQ(Json(1e300).asInt(9), 9);
    CHECK_EQ(Json(std::numeric_limits<double>::quiet_NaN()).asInt(9), 9);
    CHECK_NEAR(Json(4).asDouble(), 4.0, 0);
}

TEST(json_set_and_push_convert_type) {
    Json value(5);
    value.set("a", 1).set("b", "x");
    CHECK(value.isObject());
    value.push(1).push(2);
    CHECK(value.isArray());
    CHECK_EQ(value.asArray().size(), std::size_t{2});
}

TEST(json_dump_escapes_controls_and_keeps_cyrillic) {
    const Json value(std::string("Привет\n\t\"\\\x01\x1f\x7f"));
    CHECK_EQ(value.dump(), std::string("\"Привет\\n\\t\\\"\\\\\\u0001\\u001f\\u007f\""));
    const auto back = Json::parse(value.dump());
    REQUIRE(back.has_value());
    CHECK(*back == value);
    const Json zero(std::string("a\0b", 3));
    CHECK(Json::parse(zero.dump()) == zero);
}

TEST(json_dump_replaces_invalid_utf8) {
    const Json value(std::string("a\xFF"));
    const auto back = Json::parse(value.dump());
    REQUIRE(back.has_value());
    CHECK_EQ(back->asString(), std::string("a\xEF\xBF\xBD"));
}

TEST(json_dump_layout) {
    Json value = Json::object();
    value.set("b", Json::array()).set("a", Json(Json::Array{Json(1), Json(2)}));
    CHECK_EQ(value.dump(0), std::string(R"({"a":[1,2],"b":[]})"));
    CHECK_EQ(value.dump(2), std::string("{\n  \"a\": [\n    1,\n    2\n  ],\n  \"b\": []\n}"));
    CHECK_EQ(Json::object().dump(), std::string("{}"));
}

TEST(json_doubles_round_trip_exactly) {
    for (const double d : {0.1, 1.0, -0.0, 1.0 / 3.0, 1e-300, 1.7976931348623157e308, 5e-324, 123456789.125}) {
        const auto back = Json::parse(Json(d).dump());
        REQUIRE(back.has_value());
        CHECK(*back == Json(d));
        CHECK_EQ(std::signbit(back->asDouble(1)), std::signbit(d));
    }
    CHECK_EQ(Json(std::numeric_limits<double>::infinity()).dump(), std::string("null"));
}

TEST(json_numbers_ignore_locale) {
    // Если в системе нет локали с запятой, setlocale вернёт nullptr и проверка пройдёт на "C".
    std::setlocale(LC_ALL, "ru_RU.UTF-8");
    CHECK_EQ(Json(2.5).dump(), std::string("2.5"));
    const auto back = Json::parse("2.5");
    std::setlocale(LC_ALL, "C");
    REQUIRE(back.has_value());
    CHECK_NEAR(back->asDouble(), 2.5, 0);
}

TEST(json_integers_keep_64_bits) {
    const std::int64_t big = std::numeric_limits<std::int64_t>::min();
    const auto back = Json::parse(Json(big).dump());
    REQUIRE(back.has_value());
    CHECK_EQ(back->asInt(), big);
    const auto over = Json::parse("18446744073709551616");
    REQUIRE(over.has_value());
    CHECK_NEAR(over->asDouble(), 18446744073709551616.0, 0);
}

TEST(json_rejects_garbage) {
    for (const char* bad : {"", "  ", "{", "}", "[1,]", "{\"a\":1,}", "{a:1}", "{\"a\" 1}", "[1 2]", "01",
                            "1.", ".5", "+1", "-", "1e", "1e999", "nul", "True", "NaN", "Infinity",
                            "\"abc", "\"a\nb\"", "\"\\x\"", "{} x", "[1]]", "'a'", "//c\n1", "\"\xFF\""}) {
        CHECK(!Json::parse(bad).has_value());
    }
    CHECK(!Json::parse(std::string_view("1\0", 2)).has_value());
}

TEST(json_unicode_escapes_and_surrogates) {
    const auto pair = Json::parse(R"("\u042F\ud83d\ude00\u0041")");
    REQUIRE(pair.has_value());
    CHECK_EQ(pair->asString(), std::string("Я😀A"));
    for (const char* bad : {R"("\u12")", R"("\u12g4")", R"("\ud83d")", R"("\ud83dx")", R"("\ud83d\u0041")",
                            R"("\ude00")", R"("\u")"}) {
        CHECK(!Json::parse(bad).has_value());
    }
}

TEST(json_depth_limit_is_64) {
    CHECK(Json::parse(nested(64)).has_value());
    CHECK(!Json::parse(nested(65)).has_value());
    CHECK(!Json::parse(std::string(100000, '[')).has_value());
}

TEST(json_skips_utf8_bom) {
    CHECK(Json::parse("\xEF\xBB\xBF{}").has_value());
}
