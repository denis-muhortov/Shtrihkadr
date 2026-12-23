#include <set>
#include <string>

#include "../../src/core/settings/hotkeys.h"
#include "../check.h"

using namespace sk;

static Hotkey key(std::uint32_t modifiers, std::uint32_t code) { return {modifiers, code, true}; }
static constexpr std::uint32_t kCtrlAlt = Hotkey::kCtrl | Hotkey::kAlt;
static std::size_t at(HotkeyCommand c) { return static_cast<std::size_t>(c); }

TEST(hotkeys_defaults_follow_spec_table) {
    const HotkeyMap map = defaultHotkeys();
    const wchar_t* expected[] = {L"Ctrl+Alt+Space", L"Ctrl+Alt+R", L"Ctrl+Alt+P", L"Ctrl+Alt+S",
                                 L"Ctrl+Alt+C",     L"Ctrl+Alt+A", L"Ctrl+Alt+D", L"Ctrl+Alt+M"};
    for (std::size_t i = 0; i < kHotkeyCount; ++i) {
        CHECK(hotkeyText(map[i]) == expected[i]);
        CHECK(map[i].enabled);
        CHECK(checkHotkey(map, static_cast<HotkeyCommand>(i), map[i]) == HotkeyIssue::None);
    }
}

TEST(hotkeys_ids_and_titles_are_distinct) {
    std::set<std::string> ids;
    std::set<std::wstring> titles;
    for (std::size_t i = 0; i < kHotkeyCount; ++i) {
        const auto command = static_cast<HotkeyCommand>(i);
        CHECK(!hotkeyId(command).empty());
        CHECK(ids.insert(hotkeyId(command)).second);
        CHECK(!hotkeyTitle(command).empty());
        CHECK(titles.insert(hotkeyTitle(command)).second);
    }
}

TEST(hotkeys_text_and_empty) {
    CHECK(hotkeyText(Hotkey{}) == L"Не назначено");
    CHECK(hotkeyText(key(Hotkey::kShift | Hotkey::kWin, 0x74)) == L"Shift+Win+F5");
    CHECK(hotkeyText(key(Hotkey::kCtrl, '7')) == L"Ctrl+7");
}

TEST(hotkeys_serialize_round_trip_all_keys) {
    for (std::uint32_t code = 1; code <= 0xFE; ++code) {
        const Hotkey source{kCtrlAlt | Hotkey::kShift | Hotkey::kWin, code, code % 2 == 0};
        const auto back = parseHotkey(serializeHotkey(source));
        REQUIRE(back.has_value());
        CHECK(*back == source);
    }
    for (const bool enabled : {true, false}) {
        const Hotkey empty{0, 0, enabled};
        const auto back = parseHotkey(serializeHotkey(empty));
        REQUIRE(back.has_value());
        CHECK(*back == empty);
    }
}

TEST(hotkeys_parse_rejects_garbage) {
    CHECK(parseHotkey("ctrl+alt+space") == std::optional<Hotkey>(key(kCtrlAlt, 0x20)));
    for (const char* bad : {"Ctrl+", "+A", "Ctrl+Alt", "Ctrl+Ctrl+A", "Ctrl+A+B", "Foo+A", "Ctrl+Что", "0x", "0x100",
                            "0xZZ", "Ctrl++A"}) {
        CHECK(!parseHotkey(bad).has_value());
    }
}

TEST(hotkeys_require_modifier) {
    const HotkeyMap map = defaultHotkeys();
    CHECK(checkHotkey(map, HotkeyCommand::TogglePanel, key(0, 'Q')) == HotkeyIssue::NeedsModifier);
    CHECK(checkHotkey(map, HotkeyCommand::TogglePanel, key(Hotkey::kShift, 'Q')) == HotkeyIssue::NeedsModifier);
    CHECK(checkHotkey(map, HotkeyCommand::TogglePanel, key(Hotkey::kWin, 'Q')) == HotkeyIssue::None);
    CHECK(checkHotkey(map, HotkeyCommand::TogglePanel, Hotkey{}) == HotkeyIssue::None);
}

TEST(hotkeys_reserved_combinations) {
    const HotkeyMap map = defaultHotkeys();
    for (const Hotkey& candidate :
         {key(0, 0x2C), key(kCtrlAlt, 0x2C), key(0, 0x1B), key(Hotkey::kCtrl, 0x1B), key(Hotkey::kCtrl, 0x11),
          key(Hotkey::kAlt, 0x10), key(Hotkey::kWin, 0x5B), key(Hotkey::kCtrl, 0xA4), key(Hotkey::kAlt, 0x09),
          key(Hotkey::kAlt | Hotkey::kShift, 0x09), key(kCtrlAlt, 0x2E), key(Hotkey::kWin, 'L'),
          key(Hotkey::kAlt, 0x73), key(Hotkey::kCtrl, 0x01)}) {
        CHECK(checkHotkey(map, HotkeyCommand::TogglePanel, candidate) == HotkeyIssue::Reserved);
    }
}

TEST(hotkeys_duplicate_detection) {
    HotkeyMap map = defaultHotkeys();
    const Hotkey record = map[at(HotkeyCommand::StartRecording)];
    CHECK(checkHotkey(map, HotkeyCommand::TogglePause, record) == HotkeyIssue::Duplicate);
    CHECK(checkHotkey(map, HotkeyCommand::StartRecording, record) == HotkeyIssue::None);
    map[at(HotkeyCommand::StartRecording)].enabled = false;
    CHECK(checkHotkey(map, HotkeyCommand::TogglePause, record) == HotkeyIssue::None);
}

TEST(hotkeys_known_hints) {
    std::set<std::string> ids;
    for (const ShortcutHint& hint : knownShortcutHints()) {
        CHECK(ids.insert(hint.id).second);
        CHECK((hint.modifiers & (Hotkey::kCtrl | Hotkey::kAlt)) != 0u);
        CHECK(hint.key != 0u);
        CHECK(!hint.label.empty());
    }
    for (const char* id : {"ctrl+c", "ctrl+v", "ctrl+x", "ctrl+z", "ctrl+y", "ctrl+s", "ctrl+a", "ctrl+f", "ctrl+p",
                           "ctrl+n", "ctrl+o", "ctrl+t", "ctrl+w", "ctrl+tab", "alt+tab"}) {
        CHECK(ids.count(id) == 1u);
    }
}
