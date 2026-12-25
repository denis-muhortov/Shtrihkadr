#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "../base/json.h"
#include "../files/disk_budget.h"
#include "../geometry/geometry.h"
#include "../ink/ink_model.h"
#include "hotkeys.h"

namespace sk {

enum class ThemeChoice : std::uint8_t { System, Light, Dark };
enum class FolderMode : std::uint8_t { Standard, Shared, Separate };
enum class CameraAction : std::uint8_t { NewRegion, CurrentFrame, Monitor, Window, LastRegion };
enum class DockEdge : std::uint8_t { None, Top, Bottom, Left, Right };

struct GeneralSettings {
    bool showPanelAtLogin = true;   // false — после входа только значок в трее
    bool alwaysOnTop = true;
    bool rememberPosition = true;
    ThemeChoice theme = ThemeChoice::System;
    bool firstRunDone = false;
    bool sourceFrame = true;        // рамка вокруг того, что будет записано
    bool autostartAsked = false;    // про автозапуск уже спрашивали: в установщике или карточкой
    bool operator==(const GeneralSettings&) const = default;
};
// Автозапуск здесь не хранится: источник истины — реестр и состояние StartupApproved.

struct FolderSettings {
    FolderMode mode = FolderMode::Standard;
    std::string shared;   // UTF-8, полный путь; пусто — не выбран
    std::string videos;   // для Separate; пусто — стандартная папка видео
    std::string shots;    // для Separate; пусто — стандартная папка снимков
    // Пользователь видел фактический адрес папки и согласился с ним либо выбрал её сам.
    bool videosConfirmed = false;
    bool shotsConfirmed = false;
    bool operator==(const FolderSettings&) const = default;
};

struct VideoSettings {
    SizeProfile size = SizeProfile::Fit1080;
    int fps = 30;                 // 30 или 60
    Quality quality = Quality::Standard;
    int countdown = 3;            // 0, 3 или 5 секунд
    bool checkBeforeStart = true;
    bool operator==(const VideoSettings&) const = default;
};

struct AudioSettings {
    bool speaker = false;         // на первом запуске оба выключены
    bool microphone = false;
    bool rememberMicrophone = false;  // иначе микрофон выключается после сеанса
    std::string outputDevice;     // идентификатор конечной точки; пусто — устройство по умолчанию
    std::string inputDevice;
    float outputGain = 1.0f;      // 0..2
    float inputGain = 1.0f;
    bool windowAudioNoticeShown = false;
    bool operator==(const AudioSettings&) const = default;
};

struct ShotSettings {
    CameraAction idleAction = CameraAction::NewRegion;
    bool copyToClipboard = false;
    bool reviewBeforeSave = false;
    bool includePointer = false;
    bool operator==(const ShotSettings&) const = default;
};

struct PointerSettings {
    bool showCursor = true;
    bool halo = false;
    int haloSize = 56;                    // логические пиксели, диаметр 24..120
    std::uint32_t haloColor = 0xFFFFDF88;
    int haloOpacity = 45;                 // проценты 10..90
    bool clicks = false;
    bool shortcuts = false;
    std::vector<std::string> allowedShortcuts;  // идентификаторы из knownShortcutHints()
    bool operator==(const PointerSettings&) const = default;
};

struct InkSettings {
    // Последний цвет и толщина для каждого инструмента рисования. Индекс — InkTool.
    struct Tool { std::uint32_t color = 0xFFFFDF88; int width = 4; bool operator==(const Tool&) const = default; };
    std::vector<Tool> tools;       // ровно kInkToolCount элементов после normalize()
    bool fillShapes = false;
    int fontSize = 28;
    bool operator==(const InkSettings&) const = default;
};
inline constexpr std::size_t kInkToolCount = 7;  // Pen..Text

struct PanelPlacement {
    bool known = false;
    std::string monitor;           // имя устройства монитора
    int x = 0, y = 0;              // логический сдвиг от рабочей области монитора
    DockEdge edge = DockEdge::Top;
    bool compact = false;
    DockEdge tab = DockEdge::None;  // край, к которому язычок перенёс сам пользователь; None — ближайший к панели
    bool operator==(const PanelPlacement&) const = default;
};

struct Settings {
    static constexpr int kVersion = 1;

    GeneralSettings general;
    FolderSettings folders;
    VideoSettings video;
    AudioSettings audio;
    ShotSettings shots;
    PointerSettings pointer;
    InkSettings ink;
    PanelPlacement panel;
    HotkeyMap hotkeys = defaultHotkeys();
    bool historyEnabled = true;
    // -1 — следовать системной настройке анимации, 0 — обычное движение, 1 — уменьшенное.
    int reducedMotion = -1;

    bool operator==(const Settings&) const = default;
};

void normalize(Settings& settings);  // вернуть значения в допустимые границы
Json settingsToJson(const Settings& settings);
Settings settingsFromJson(const Json& json);  // неизвестные и неверные поля заменяются исходными

}  // namespace sk
