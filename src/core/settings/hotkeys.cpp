#include "hotkeys.h"

#include <charconv>
#include <system_error>

#include "../base/text.h"

namespace sk {
namespace {

// Коды виртуальных клавиш Windows; заголовки Windows в ядре недоступны.
constexpr std::uint32_t kTab = 0x09, kShiftKey = 0x10, kControlKey = 0x11, kMenuKey = 0x12, kEscape = 0x1B,
                        kSpace = 0x20, kPrintScreen = 0x2C, kDelete = 0x2E, kLeftWin = 0x5B, kRightWin = 0x5C,
                        kF4 = 0x73, kFirstSideModifier = 0xA0, kLastSideModifier = 0xA5, kLastKey = 0xFE;
constexpr std::uint32_t kAllModifiers = Hotkey::kAlt | Hotkey::kCtrl | Hotkey::kShift | Hotkey::kWin;

struct Command {
    const char* id;
    const wchar_t* title;
    std::uint32_t key;
};
// Порядок совпадает с HotkeyCommand.
constexpr Command kCommands[kHotkeyCount] = {
    {"togglePanel", L"Развернуть или свернуть панель", kSpace},
    {"startRecording", L"Начать запись", 'R'},
    {"togglePause", L"Пауза и продолжение", 'P'},
    {"stopRecording", L"Остановить и сохранить", 'S'},
    {"shotCurrent", L"Снять текущий кадр", 'C'},
    {"shotRegion", L"Снимок новой области", 'A'},
    {"toggleDrawing", L"Рисование", 'D'},
    {"toggleMicrophone", L"Микрофон", 'M'},
};

struct ModifierName {
    std::uint32_t bit;
    const char* name;
};
constexpr ModifierName kModifierNames[] = {
    {Hotkey::kCtrl, "Ctrl"}, {Hotkey::kAlt, "Alt"}, {Hotkey::kShift, "Shift"}, {Hotkey::kWin, "Win"}};

struct KeyName {
    std::uint32_t key;
    const char* name;
};
// Имена не содержат «+»: он разделяет части сочетания.
constexpr KeyName kKeyNames[] = {
    {0x08, "Backspace"}, {kTab, "Tab"},        {0x0D, "Enter"},     {0x13, "Pause"},   {kEscape, "Esc"},
    {kSpace, "Space"},   {0x21, "PageUp"},     {0x22, "PageDown"},  {0x23, "End"},     {0x24, "Home"},
    {0x25, "Left"},      {0x26, "Up"},         {0x27, "Right"},     {0x28, "Down"},    {kPrintScreen, "PrintScreen"},
    {0x2D, "Insert"},    {kDelete, "Delete"},  {0x6A, "NumMul"},    {0x6B, "NumAdd"},  {0x6D, "NumSub"},
    {0x6E, "NumDot"},    {0x6F, "NumDiv"},     {0xBA, ";"},         {0xBB, "="},       {0xBC, ","},
    {0xBD, "-"},         {0xBE, "."},          {0xBF, "/"},         {0xC0, "`"},       {0xDB, "["},
    {0xDC, "\\"},        {0xDD, "]"},          {0xDE, "'"},
};

std::string keyName(std::uint32_t key) {
    if ((key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z')) return std::string(1, static_cast<char>(key));
    if (key >= 0x70 && key <= 0x87) return "F" + std::to_string(key - 0x6F);
    if (key >= 0x60 && key <= 0x69) return "Num" + std::to_string(key - 0x60);
    for (const KeyName& k : kKeyNames) {
        if (k.key == key) return k.name;
    }
    static constexpr char kHex[] = "0123456789ABCDEF";
    return std::string{'0', 'x', kHex[(key >> 4) & 0xF], kHex[key & 0xF]};
}

bool sameName(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(a[i]) != lower(b[i])) return false;
    }
    return true;
}

std::optional<std::uint32_t> keyCode(std::string_view name) {
    if (name.size() > 2 && sameName(name.substr(0, 2), "0x")) {
        std::uint32_t code = 0;
        const auto [end, error] = std::from_chars(name.data() + 2, name.data() + name.size(), code, 16);
        if (error != std::errc{} || end != name.data() + name.size() || code == 0 || code > kLastKey) {
            return std::nullopt;
        }
        return code;
    }
    for (std::uint32_t code = 1; code <= kLastKey; ++code) {
        const std::string candidate = keyName(code);
        if (candidate[0] == '0' && candidate.size() > 1) continue;  // безымянные разобраны выше
        if (sameName(candidate, name)) return code;
    }
    return std::nullopt;
}

std::string combination(const Hotkey& hotkey) {
    std::string out;
    for (const ModifierName& m : kModifierNames) {
        if (hotkey.modifiers & m.bit) out += std::string(m.name) + '+';
    }
    return out + keyName(hotkey.key);
}

bool isReserved(const Hotkey& h) {
    const std::uint32_t key = h.key;
    const std::uint32_t mods = h.modifiers;
    if (key > kLastKey || key < 0x08 || (mods & ~kAllModifiers) != 0) return true;  // ниже 0x08 — кнопки мыши
    if (key == kPrintScreen || key == kEscape) return true;
    if (key == kShiftKey || key == kControlKey || key == kMenuKey || key == kLeftWin || key == kRightWin ||
        (key >= kFirstSideModifier && key <= kLastSideModifier)) {
        return true;
    }
    const bool alt = (mods & Hotkey::kAlt) != 0;
    const bool ctrl = (mods & Hotkey::kCtrl) != 0;
    if (alt && (key == kTab || (!ctrl && (key == kF4 || key == kSpace)))) return true;
    if (alt && ctrl && key == kDelete) return true;
    return mods == Hotkey::kWin && (key == 'L' || key == kTab);
}

}  // namespace

HotkeyMap defaultHotkeys() {
    HotkeyMap map{};
    for (std::size_t i = 0; i < kHotkeyCount; ++i) map[i] = {Hotkey::kCtrl | Hotkey::kAlt, kCommands[i].key, true};
    return map;
}

std::string hotkeyId(HotkeyCommand command) {
    const auto i = static_cast<std::size_t>(command);
    return i < kHotkeyCount ? kCommands[i].id : "";
}

std::wstring hotkeyTitle(HotkeyCommand command) {
    const auto i = static_cast<std::size_t>(command);
    return i < kHotkeyCount ? kCommands[i].title : L"";
}

std::wstring hotkeyText(const Hotkey& hotkey) {
    return hotkey.empty() ? std::wstring(L"Не назначено") : toWide(combination(hotkey));
}

// «off:» — команда отключена, но сочетание запомнено.
std::string serializeHotkey(const Hotkey& hotkey) {
    std::string out = hotkey.enabled ? "" : "off:";
    if (!hotkey.empty()) out += combination(hotkey);
    return out;
}

std::optional<Hotkey> parseHotkey(std::string_view text) {
    Hotkey result;
    if (text.substr(0, 4) == "off:") {
        result.enabled = false;
        text.remove_prefix(4);
    }
    if (text.empty()) return result;
    std::size_t plus = 0;
    while ((plus = text.find('+')) != std::string_view::npos) {
        const std::string_view part = text.substr(0, plus);
        std::uint32_t bit = 0;
        for (const ModifierName& m : kModifierNames) {
            if (sameName(part, m.name)) bit = m.bit;
        }
        if (bit == 0 || (result.modifiers & bit) != 0) return std::nullopt;
        result.modifiers |= bit;
        text.remove_prefix(plus + 1);
    }
    const auto code = keyCode(text);
    if (!code) return std::nullopt;
    result.key = *code;
    return result;
}

HotkeyIssue checkHotkey(const HotkeyMap& map, HotkeyCommand command, const Hotkey& candidate) {
    if (candidate.empty()) return HotkeyIssue::None;  // снять назначение можно всегда
    if (isReserved(candidate)) return HotkeyIssue::Reserved;
    if ((candidate.modifiers & (Hotkey::kCtrl | Hotkey::kAlt | Hotkey::kWin)) == 0) return HotkeyIssue::NeedsModifier;
    // Отключённые команды не регистрируются и сочетание не занимают.
    for (std::size_t i = 0; candidate.enabled && i < kHotkeyCount; ++i) {
        const Hotkey& other = map[i];
        if (i != static_cast<std::size_t>(command) && other.enabled && other.key == candidate.key &&
            other.modifiers == candidate.modifiers) {
            return HotkeyIssue::Duplicate;
        }
    }
    return HotkeyIssue::None;
}

const std::vector<ShortcutHint>& knownShortcutHints() {
    static const std::vector<ShortcutHint> hints = [] {
        constexpr std::uint32_t ctrl = Hotkey::kCtrl;
        std::vector<ShortcutHint> list;
        const auto add = [&list](std::uint32_t modifiers, std::uint32_t key) {
            const std::string label = combination({modifiers, key, true});
            std::string id = label;
            for (char& c : id) {
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            }
            list.push_back({id, modifiers, key, toWide(label)});
        };
        for (const char key : std::string_view("CVXZYSAFPNOTW")) add(ctrl, static_cast<std::uint32_t>(key));
        add(ctrl, kTab);
        add(ctrl | Hotkey::kShift, kTab);
        add(ctrl | Hotkey::kShift, 'T');
        add(ctrl | Hotkey::kShift, 'Z');
        add(Hotkey::kAlt, kTab);
        add(Hotkey::kAlt, kF4);
        return list;
    }();
    return hints;
}

}  // namespace sk
