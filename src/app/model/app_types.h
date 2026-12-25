#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "../../core/ink/ink_model.h"
#include "../../core/ui/icons.h"
#include "../../engine/record/recorder.h"

namespace sk {

// Все действия пользователя. Панель, меню, трей и горячие клавиши вызывают одну точку
// AppController::execute, поэтому поведение не зависит от способа вызова.
enum class Command : std::uint8_t {
    // Панель
    // Свёрнутая панель остаётся язычком у края экрана, спрятанная — только значком в трее.
    TogglePanel, ShowPanel, HidePanel, ToggleCompact, TogglePin, ToggleFrame,
    // Запись
    ChooseSource, StartRecording, SkipCountdown, RestartCountdown, CancelCountdown,
    TogglePause, RestoreSource, StopRecording, ToggleMicrophone, ToggleSpeaker,
    // Демонстрация
    ToggleDrawing, EditMasks, RemoveMasks, CheckFrame, ToggleCursor, ToggleHalo, ToggleClicks, ToggleShortcuts,
    // Снимки
    ShotDefault, ShotCurrent, ShotMonitor, ShotWindow, ShotLastRegion, ShotRegion,
    // Окна программы
    OpenHistory, OpenSettings, OpenAudioSettings, OpenFolderSettings, OpenHotkeySettings, OpenHelp,
    OpenVideoFolder, OpenShotFolder, Exit,
};

struct CommandInfo {
    Command command;
    Icon icon;
    std::wstring_view title;          // подпись в меню, подсказка и доступное имя
    std::optional<HotkeyCommand> hotkey;
};
// Подпись и значок с учётом состояния: «Пауза» и «Продолжить», «Включить микрофон» и «Выключить микрофон».
struct AppState;
CommandInfo describe(Command command, const AppState& state);

// Выбранный источник видео вместе с тем, что показать пользователю.
struct SourceView {
    CaptureTarget target;
    Icon icon = Icon::Monitor;
    std::wstring title;       // «Экран 1», название окна, «Область»
    std::wstring details;     // «2560 × 1440 · Основной»
    std::wstring output;      // «Видео 1920 × 1080»
    TargetStatus status = TargetStatus::Gone;
};

// Сообщение рядом с панелью. Тексты и действия — раздел 13 спецификации.
enum class CardKind : std::uint8_t { Info, Success, Attention, Error };
struct CardAction {
    std::wstring title;
    Icon icon = Icon::Check;
    std::function<void()> run;   // карточка закрывается сама, если keepOpen == false
    bool primary = false;
    bool keepOpen = false;
};
struct CardContent {
    CardKind kind = CardKind::Info;
    std::wstring title;
    std::wstring text;
    std::vector<CardAction> actions;  // до 4
    std::size_t focus = 0;            // действие, на которое встаёт клавиатура; у опасных вопросов — «Отмена»
    Image picture;                    // обложка или миниатюра; может быть пустой
    int autoHideMs = 0;               // 0 — до закрытия пользователем
    std::string tag;                  // карточка с тем же тегом заменяется, а не добавляется
    // Держит то, что больше нигде не сохранено: без крестика, Esc её не закрывает, другие карточки
    // не вытесняют. Уходит только по действию или closeCard.
    bool holds = false;
};

enum class PanelMode : std::uint8_t { Ready, Countdown, Recording, Paused, Attention, Saving };

// Что сейчас раскрыто у панели. По нему поворачиваются стрелки, а повторный щелчок закрывает раскрытое.
enum class PanelPopup : std::uint8_t { None, Sources, Camera, More, Microphone, Speaker };

// Единый снимок состояния для интерфейса. Меняет только AppController в потоке интерфейса.
struct AppState {
    PanelMode mode = PanelMode::Ready;
    bool preparing = false;       // идёт проверка перед стартом, «Запись» временно недоступна
    RecorderStatus recorder;
    std::optional<SourceView> source;
    bool microphone = false;      // выбор пользователя; во время записи совпадает с recorder
    bool speaker = false;
    bool drawing = false;
    InkTool tool = InkTool::Pen;
    std::size_t maskCount = 0;
    bool panelVisible = true;
    bool compact = false;         // панель свёрнута в язычок у края экрана
    PanelPopup popup = PanelPopup::None;
    bool pinned = true;
    // Причина для PanelMode::Attention. На обычной паузе пусто; в Paused может быть «Пауза для проверки».
    std::wstring attention;
    bool darkTheme = false;
    bool highContrast = false;
    bool reducedMotion = false;
    bool touch = false;           // планшетный режим: кнопки 44 × 44 вместо 36 × 36
};

enum class AppChange : std::uint32_t {
    Mode = 1, Source = 2, Audio = 4, Drawing = 8, Masks = 16, Panel = 32,
    Settings = 64, History = 128, Theme = 256, Tick = 512,  // Tick — таймер и уровни, ~10 раз в секунду
    Display = 1024,  // изменился набор мониторов или их масштаб
    Popup = 2048,    // раскрылось или закрылось меню либо выбор источника
    All = 0xFFFFFFFF,
};
constexpr AppChange operator|(AppChange a, AppChange b) {
    return static_cast<AppChange>(static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b));
}
constexpr bool has(AppChange set, AppChange flag) {
    return (static_cast<std::uint32_t>(set) & static_cast<std::uint32_t>(flag)) != 0;
}

}  // namespace sk
