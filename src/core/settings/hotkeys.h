#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sk {

enum class HotkeyCommand : std::uint8_t {
    TogglePanel, StartRecording, TogglePause, StopRecording,
    ShotCurrent, ShotRegion, ToggleDrawing, ToggleMicrophone,
    Count,
};
inline constexpr std::size_t kHotkeyCount = static_cast<std::size_t>(HotkeyCommand::Count);

// Биты совпадают с MOD_* из RegisterHotKey, key — код виртуальной клавиши Windows.
struct Hotkey {
    static constexpr std::uint32_t kAlt = 1, kCtrl = 2, kShift = 4, kWin = 8;
    std::uint32_t modifiers = 0;
    std::uint32_t key = 0;
    bool enabled = true;

    bool empty() const { return key == 0; }
    bool operator==(const Hotkey&) const = default;
};

using HotkeyMap = std::array<Hotkey, kHotkeyCount>;

HotkeyMap defaultHotkeys();                       // таблица раздела 12
std::string hotkeyId(HotkeyCommand command);      // ключ в settings.json, латиницей
std::wstring hotkeyTitle(HotkeyCommand command);  // русское название действия
std::wstring hotkeyText(const Hotkey& hotkey);    // «Ctrl+Alt+Space»; «Не назначено» для пустого
std::string serializeHotkey(const Hotkey& hotkey);
std::optional<Hotkey> parseHotkey(std::string_view text);

// Допустимость назначения: нужен Ctrl, Alt или Win вместе с клавишей; Print Screen, Esc,
// одиночные модификаторы и системные сочетания (Alt+Tab, Ctrl+Alt+Delete, Win+L) запрещены.
enum class HotkeyIssue : std::uint8_t { None, NeedsModifier, Reserved, Duplicate };
HotkeyIssue checkHotkey(const HotkeyMap& map, HotkeyCommand command, const Hotkey& candidate);

// Подсказки сочетаний в ролике: только явно разрешённые команды с Ctrl или Alt.
struct ShortcutHint {
    std::string id;        // «ctrl+c»
    std::uint32_t modifiers = 0;
    std::uint32_t key = 0;
    std::wstring label;    // «Ctrl+C»
};
const std::vector<ShortcutHint>& knownShortcutHints();  // Ctrl+C, V, X, Z, Y, S, A, F, P, N, O, T, W, Tab, Alt+Tab…

}  // namespace sk
