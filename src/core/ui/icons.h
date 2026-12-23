#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace sk {

// Соответствие «команда → SVG → русское название». Источник — assets/README.md.
// Название служит подсказкой и доступным именем, если контрол не задаёт более точное.
enum class IconGroup : std::uint8_t {
    Capture, Recording, Drawing, Editing, Presentation, Files, Navigation, Windows, Settings,
};

enum class Icon : std::uint8_t {
    // Capture
    Monitor, Window, Region, Identify, LastRegion, Screenshot, Snapshot, Video, Countdown,
    // Recording
    Record, Pause, Resume, Stop, Restart, Microphone, MicrophoneOff, Speaker, SpeakerOff, Volume, AudioLevel,
    // Drawing
    Pen, Marker, Line, Arrow, Rectangle, Ellipse, Text, Select, Eraser, Color, StrokeWidth,
    // Editing
    Undo, Redo, Clear, Crop, Fill, Shield, Mask, Blur, Pixelate,
    // Presentation
    Cursor, Halo, Click, Keyboard, Eye, EyeOff, Pin, PinOff,
    // Files
    Folder, FolderOpen, FileVideo, FileImage, Save, Copy, Clipboard, Play, Rename, Trash,
    // Navigation
    History, Search, Restore, ExternalLink, Grip, More, ChevronDown, ChevronRight, Back, Refresh,
    // Windows
    Close, Minimize, Expand, Compact, Plus, Minus, SystemTheme, Sun, Moon, Exit,
    // Settings
    Settings, Sliders, Startup, Hotkey, Info, Help, Warning, Error, Check,
};

struct IconInfo {
    Icon icon;
    IconGroup group;
    std::string_view file;    // имя SVG без расширения
    std::wstring_view title;  // русское название команды
};

inline constexpr std::size_t kIconCount = 87;

inline constexpr std::array<IconInfo, kIconCount> kIcons{{
    {Icon::Monitor, IconGroup::Capture, "monitor", L"Выбрать экран"},
    {Icon::Window, IconGroup::Capture, "window", L"Выбрать окно"},
    {Icon::Region, IconGroup::Capture, "region", L"Выделить область"},
    {Icon::Identify, IconGroup::Capture, "identify", L"Показать номера экранов"},
    {Icon::LastRegion, IconGroup::Capture, "last-region", L"Повторить область"},
    {Icon::Screenshot, IconGroup::Capture, "screenshot", L"Сделать снимок"},
    {Icon::Snapshot, IconGroup::Capture, "snapshot", L"Снять текущий кадр"},
    {Icon::Video, IconGroup::Capture, "video", L"Режим видеозаписи"},
    {Icon::Countdown, IconGroup::Capture, "countdown", L"Отсчёт"},
    {Icon::Record, IconGroup::Recording, "record", L"Начать запись"},
    {Icon::Pause, IconGroup::Recording, "pause", L"Пауза"},
    {Icon::Resume, IconGroup::Recording, "resume", L"Продолжить запись"},
    {Icon::Stop, IconGroup::Recording, "stop", L"Остановить и сохранить"},
    {Icon::Restart, IconGroup::Recording, "restart", L"Начать заново"},
    {Icon::Microphone, IconGroup::Recording, "microphone", L"Микрофон включён"},
    {Icon::MicrophoneOff, IconGroup::Recording, "microphone-off", L"Микрофон выключен"},
    {Icon::Speaker, IconGroup::Recording, "speaker", L"Звук компьютера включён"},
    {Icon::SpeakerOff, IconGroup::Recording, "speaker-off", L"Звук компьютера выключен"},
    {Icon::Volume, IconGroup::Recording, "volume", L"Громкость"},
    {Icon::AudioLevel, IconGroup::Recording, "audio-level", L"Уровень сигнала"},
    {Icon::Pen, IconGroup::Drawing, "pen", L"Карандаш"},
    {Icon::Marker, IconGroup::Drawing, "marker", L"Маркер"},
    {Icon::Line, IconGroup::Drawing, "line", L"Линия"},
    {Icon::Arrow, IconGroup::Drawing, "arrow", L"Стрелка"},
    {Icon::Rectangle, IconGroup::Drawing, "rectangle", L"Прямоугольник"},
    {Icon::Ellipse, IconGroup::Drawing, "ellipse", L"Эллипс"},
    {Icon::Text, IconGroup::Drawing, "text", L"Текст"},
    {Icon::Select, IconGroup::Drawing, "select", L"Выделить объект"},
    {Icon::Eraser, IconGroup::Drawing, "eraser", L"Ластик"},
    {Icon::Color, IconGroup::Drawing, "color", L"Цвет"},
    {Icon::StrokeWidth, IconGroup::Drawing, "stroke-width", L"Толщина линии"},
    {Icon::Undo, IconGroup::Editing, "undo", L"Отменить"},
    {Icon::Redo, IconGroup::Editing, "redo", L"Повторить"},
    {Icon::Clear, IconGroup::Editing, "clear", L"Очистить рисунки"},
    {Icon::Crop, IconGroup::Editing, "crop", L"Обрезать"},
    {Icon::Fill, IconGroup::Editing, "fill", L"Заливка"},
    {Icon::Shield, IconGroup::Editing, "shield", L"Управление масками"},
    {Icon::Mask, IconGroup::Editing, "mask", L"Непрозрачная плашка"},
    {Icon::Blur, IconGroup::Editing, "blur", L"Размытие"},
    {Icon::Pixelate, IconGroup::Editing, "pixelate", L"Мозаика"},
    {Icon::Cursor, IconGroup::Presentation, "cursor", L"Обычный курсор"},
    {Icon::Halo, IconGroup::Presentation, "halo", L"Подсветка курсора"},
    {Icon::Click, IconGroup::Presentation, "click", L"Показать клики"},
    {Icon::Keyboard, IconGroup::Presentation, "keyboard", L"Показать сочетания"},
    {Icon::Eye, IconGroup::Presentation, "eye", L"Показать"},
    {Icon::EyeOff, IconGroup::Presentation, "eye-off", L"Скрыть"},
    {Icon::Pin, IconGroup::Presentation, "pin", L"Закрепить поверх окон"},
    {Icon::PinOff, IconGroup::Presentation, "pin-off", L"Открепить"},
    {Icon::Folder, IconGroup::Files, "folder", L"Выбрать папку"},
    {Icon::FolderOpen, IconGroup::Files, "folder-open", L"Показать в Проводнике"},
    {Icon::FileVideo, IconGroup::Files, "file-video", L"Видео MP4"},
    {Icon::FileImage, IconGroup::Files, "file-image", L"Снимок PNG"},
    {Icon::Save, IconGroup::Files, "save", L"Сохранить"},
    {Icon::Copy, IconGroup::Files, "copy", L"Копировать"},
    {Icon::Clipboard, IconGroup::Files, "clipboard", L"Буфер обмена"},
    {Icon::Play, IconGroup::Files, "play", L"Воспроизвести"},
    {Icon::Rename, IconGroup::Files, "rename", L"Переименовать"},
    {Icon::Trash, IconGroup::Files, "trash", L"В корзину"},
    {Icon::History, IconGroup::Navigation, "history", L"Последние файлы"},
    {Icon::Search, IconGroup::Navigation, "search", L"Поиск"},
    {Icon::Restore, IconGroup::Navigation, "restore", L"Восстановить запись"},
    {Icon::ExternalLink, IconGroup::Navigation, "external-link", L"Открыть отдельно"},
    {Icon::Grip, IconGroup::Navigation, "grip", L"Переместить панель"},
    {Icon::More, IconGroup::Navigation, "more", L"Дополнительные действия"},
    {Icon::ChevronDown, IconGroup::Navigation, "chevron-down", L"Раскрыть меню"},
    {Icon::ChevronRight, IconGroup::Navigation, "chevron-right", L"Перейти к разделу"},
    {Icon::Back, IconGroup::Navigation, "back", L"Назад"},
    {Icon::Refresh, IconGroup::Navigation, "refresh", L"Обновить"},
    {Icon::Close, IconGroup::Windows, "close", L"Закрыть"},
    {Icon::Minimize, IconGroup::Windows, "minimize", L"Свернуть"},
    {Icon::Expand, IconGroup::Windows, "expand", L"Развернуть"},
    {Icon::Compact, IconGroup::Windows, "compact", L"Компактный режим"},
    {Icon::Plus, IconGroup::Windows, "plus", L"Увеличить"},
    {Icon::Minus, IconGroup::Windows, "minus", L"Уменьшить"},
    {Icon::SystemTheme, IconGroup::Windows, "system-theme", L"Системная тема"},
    {Icon::Sun, IconGroup::Windows, "sun", L"Светлая тема"},
    {Icon::Moon, IconGroup::Windows, "moon", L"Тёмная тема"},
    {Icon::Exit, IconGroup::Windows, "exit", L"Выйти"},
    {Icon::Settings, IconGroup::Settings, "settings", L"Настройки"},
    {Icon::Sliders, IconGroup::Settings, "sliders", L"Параметры"},
    {Icon::Startup, IconGroup::Settings, "startup", L"Автозапуск"},
    {Icon::Hotkey, IconGroup::Settings, "hotkey", L"Горячая клавиша"},
    {Icon::Info, IconGroup::Settings, "info", L"Информация"},
    {Icon::Help, IconGroup::Settings, "help", L"Помощь"},
    {Icon::Warning, IconGroup::Settings, "warning", L"Предупреждение"},
    {Icon::Error, IconGroup::Settings, "error", L"Ошибка"},
    {Icon::Check, IconGroup::Settings, "check", L"Подтвердить"},
}};

constexpr const IconInfo& iconInfo(Icon icon) { return kIcons[static_cast<std::size_t>(icon)]; }

constexpr std::optional<Icon> iconByFile(std::string_view file) {
    for (const auto& info : kIcons)
        if (info.file == file) return info.icon;
    return std::nullopt;
}

}  // namespace sk
