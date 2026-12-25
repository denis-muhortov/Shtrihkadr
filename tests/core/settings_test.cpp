#include <limits>
#include <string>

#include "../../src/core/settings/settings.h"
#include "../check.h"

using namespace sk;

static Settings changed() {
    Settings s;
    s.general = {false, false, false, ThemeChoice::Dark, true, false, true};
    s.folders = {FolderMode::Separate, "D:\\Общее", "D:\\Видео", "E:\\Снимки", true, false};
    s.video = {SizeProfile::Source, 60, Quality::High, 5, false};
    s.audio = {true, true, true, "out-{1}", "in-{2}", 0.3f, 1.7f, true};
    s.shots = {CameraAction::LastRegion, true, true, true};
    s.pointer = {false, true, 72, 0x80112233u, 75, true, true, {"ctrl+c", "alt+tab"}};
    s.ink.tools.assign(kInkToolCount, {0xFF00FF00u, 8});
    s.ink.tools[1] = {0x55FFFF00u, 24};
    s.ink.fillShapes = true;
    s.ink.fontSize = 40;
    s.panel = {true, "\\\\.\\DISPLAY2", -15, 240, DockEdge::Left, true, DockEdge::Right};
    s.hotkeys[0] = {Hotkey::kCtrl | Hotkey::kShift, 0x77, true};
    s.hotkeys[1].enabled = false;
    s.hotkeys[2] = {};
    s.historyEnabled = false;
    s.reducedMotion = 1;
    return s;
}

static Settings reload(const Settings& s) {
    const auto json = Json::parse(settingsToJson(s).dump());
    return json ? settingsFromJson(*json) : Settings{};
}

TEST(settings_full_round_trip) {
    const Settings s = changed();
    CHECK(reload(s) == s);
    Settings defaults;
    normalize(defaults);
    CHECK(reload(defaults) == defaults);
}

TEST(settings_defaults_from_garbage) {
    Settings defaults;
    normalize(defaults);
    CHECK_EQ(defaults.ink.tools.size(), kInkToolCount);
    CHECK(!defaults.audio.speaker);
    CHECK(!defaults.audio.microphone);
    CHECK(settingsFromJson(Json()) == defaults);
    CHECK(settingsFromJson(Json("мусор")) == defaults);
    CHECK(settingsFromJson(Json::array()) == defaults);
    Json wrong = Json::object();
    for (const char* k : {"general", "folders", "video", "audio", "shots", "pointer", "ink", "panel", "hotkeys",
                          "historyEnabled", "reducedMotion", "extra"}) {
        wrong.set(k, "не объект");
    }
    CHECK(settingsFromJson(wrong) == defaults);
}

TEST(settings_bad_field_keeps_neighbours) {
    const Settings source = changed();
    const Json good = settingsToJson(source);
    for (const auto& [section, body] : good.asObject()) {
        if (!body.isObject()) continue;
        for (const auto& [name, value] : body.asObject()) {
            Json damaged = good;
            Json part = body;
            part.set(name, Json(Json::Array{Json(Json::object())}));
            damaged.set(section, part);
            const Settings loaded = settingsFromJson(damaged);
            // Меняется не больше испорченного поля: остальные секции и поля на месте.
            const Json again = settingsToJson(loaded);
            for (const auto& [otherSection, otherBody] : good.asObject()) {
                if (otherSection != section) {
                    CHECK(again[otherSection] == otherBody);
                    continue;
                }
                for (const auto& [otherName, otherValue] : otherBody.asObject()) {
                    if (otherName != name) CHECK(again[section][otherName] == otherValue);
                }
            }
        }
    }
}

TEST(settings_unknown_enum_and_wrong_numbers) {
    const auto json = Json::parse(
        R"({"general":{"theme":"pink","alwaysOnTop":false},"video":{"fps":45,"countdown":4,"quality":17,"size":"huge"},)"
        R"("folders":{"mode":"cloud","shared":"D:\\x"},"shots":{"idleAction":""},"panel":{"edge":"middle","tab":7,"x":1e300},)"
        R"("pointer":{"haloColor":-1,"allowedShortcuts":["ctrl+c",5,"rm -rf","ctrl+c"]},"reducedMotion":7})");
    REQUIRE(json.has_value());
    const Settings s = settingsFromJson(*json);
    CHECK(s.general.theme == ThemeChoice::System);
    CHECK(!s.general.alwaysOnTop);
    CHECK_EQ(s.video.fps, 30);
    CHECK_EQ(s.video.countdown, 3);
    CHECK(s.video.quality == Quality::Standard);
    CHECK(s.video.size == SizeProfile::Fit1080);
    CHECK(s.folders.mode == FolderMode::Standard);
    CHECK_EQ(s.folders.shared, std::string("D:\\x"));
    CHECK(s.shots.idleAction == CameraAction::NewRegion);
    CHECK(s.panel.edge == DockEdge::Top);
    CHECK(s.panel.tab == DockEdge::None);
    CHECK_EQ(s.panel.x, 0);
    CHECK_EQ(s.pointer.haloColor, 0xFFFFDF88u);
    CHECK(s.pointer.allowedShortcuts == std::vector<std::string>{"ctrl+c"});
    CHECK_EQ(s.reducedMotion, -1);
}

TEST(settings_normalize_clamps_ranges) {
    Settings s;
    s.audio.outputGain = -1.0f;
    s.audio.inputGain = std::numeric_limits<float>::quiet_NaN();
    s.pointer.haloSize = 5;
    s.pointer.haloOpacity = 100;
    s.ink.tools.assign(12, {0xFFFFFFFFu, 1000});
    s.ink.fontSize = 1;
    s.video.fps = 0;
    s.reducedMotion = -5;
    normalize(s);
    CHECK_NEAR(s.audio.outputGain, 0.0, 0);
    CHECK_NEAR(s.audio.inputGain, 1.0, 0);
    CHECK_EQ(s.pointer.haloSize, 24);
    CHECK_EQ(s.pointer.haloOpacity, 90);
    CHECK_EQ(s.ink.tools.size(), kInkToolCount);
    CHECK_EQ(s.ink.tools[0].width, 64);
    CHECK_EQ(s.ink.fontSize, 8);
    CHECK_EQ(s.video.fps, 30);
    CHECK_EQ(s.reducedMotion, -1);
    s.pointer.haloSize = 500;
    s.pointer.haloOpacity = 0;
    s.audio.outputGain = 9.0f;
    normalize(s);
    CHECK_EQ(s.pointer.haloSize, 120);
    CHECK_EQ(s.pointer.haloOpacity, 10);
    CHECK_NEAR(s.audio.outputGain, 2.0, 0);
}

TEST(settings_dangerous_hotkeys_fall_back) {
    // Голый Esc или Print Screen из отредактированного файла не должны стать глобальными.
    Json keys = Json::object();
    keys.set("togglePanel", "Esc").set("startRecording", "R").set("togglePause", "PrintScreen");
    keys.set("stopRecording", "Ctrl+Alt+F9").set("shotCurrent", 5);
    Json json = Json::object();
    json.set("hotkeys", keys);
    const Settings s = settingsFromJson(json);
    const HotkeyMap defaults = defaultHotkeys();
    CHECK(s.hotkeys[0] == defaults[0]);
    CHECK(s.hotkeys[1] == defaults[1]);
    CHECK(s.hotkeys[2] == defaults[2]);
    CHECK(s.hotkeys[3].key == 0x78u);
    CHECK(s.hotkeys[4] == defaults[4]);
    CHECK(s.hotkeys[5] == defaults[5]);
}

TEST(settings_fallback_hotkey_does_not_duplicate_another_command) {
    // Панели вручную отдали сочетание записи, а записи — недопустимый Esc.
    Json keys = Json::object();
    keys.set("togglePanel", "Ctrl+Alt+R").set("startRecording", "Esc");
    Json json = Json::object();
    json.set("hotkeys", keys);
    const Settings s = settingsFromJson(json);
    CHECK(s.hotkeys[0] == defaultHotkeys()[1]);
    CHECK(s.hotkeys[1].empty());
}

TEST(settings_old_cloud_answer_covers_both_kinds) {
    const auto old = Json::parse(R"({"folders":{"cloudNoticeShown":true}})");
    REQUIRE(old.has_value());
    CHECK(settingsFromJson(*old).folders.videosConfirmed);
    CHECK(settingsFromJson(*old).folders.shotsConfirmed);
    CHECK(!settingsFromJson(Json::object()).folders.shotsConfirmed);
}
