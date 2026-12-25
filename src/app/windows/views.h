#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../model/app_controller.h"

// Окна приложения глазами WindowHost. Каждый класс реализован рядом со своей страницей XAML.
// Все методы вызываются в потоке интерфейса; окна создаются при первом показе.
namespace sk {

// Панель: готовность, отсчёт, запись, пауза, внимание, сохранение, язычок у края экрана.
class PanelView {
public:
    static std::unique_ptr<PanelView> create();
    virtual ~PanelView() = default;
    virtual void show(bool activate) = 0;
    virtual void hide() = 0;
    virtual void leave() = 0;        // вернуть ввод окну, которое было активным до панели
    virtual void closeMenus() = 0;
    virtual HWND handle() const = 0;
    virtual RectI rect() const = 0;  // карточка без поля тени; пусто, если скрыта
};

// Выбор источника. Тот же список служит для отдельного снимка экрана или окна.
class SourcePickerView {
public:
    static std::unique_ptr<SourcePickerView> create();
    virtual ~SourcePickerView() = default;
    virtual void show() = 0;
    virtual void pickMonitor(std::function<void(std::optional<std::wstring>)> done) = 0;
    virtual void pickWindow(std::function<void(HWND)> done) = 0;
    virtual void closeTabs() = 0;    // только вкладки у панели: разовый выбор для снимка остаётся
    virtual void close() = 0;        // незавершённый выбор отменяется
};

// Карточки у панели. Новая с тем же тегом заменяет прежнюю.
class CardStackView {
public:
    static std::unique_ptr<CardStackView> create();
    virtual ~CardStackView() = default;
    virtual void show(CardContent card) = 0;
    virtual void close(const std::string& tag) = 0;
    virtual void closeResults() = 0;  // «Сохранено» и подобное: открывается обычное окно, карточка закрыла бы его
};

class SettingsView {
public:
    static std::unique_ptr<SettingsView> create();
    virtual ~SettingsView() = default;
    virtual void show(SettingsSection section) = 0;
};

class HistoryView {
public:
    static std::unique_ptr<HistoryView> create();
    virtual ~HistoryView() = default;
    virtual void show() = 0;
};

class HelpView {
public:
    static std::unique_ptr<HelpView> create();
    virtual ~HelpView() = default;
    virtual void show() = 0;
};

// Палитра рисования над панелью. Управляет app().ink().
class PaletteView {
public:
    static std::unique_ptr<PaletteView> create();
    virtual ~PaletteView() = default;
    virtual void setVisible(bool visible) = 0;
};

// Выделение области и номера экранов: Win32 + Direct2D, без XAML-фона.
class RegionOverlay {
public:
    static std::unique_ptr<RegionOverlay> create();
    virtual ~RegionOverlay() = default;
    virtual void pick(std::vector<FrozenMonitor> frozen, std::optional<AppWindows::RegionChoice> last,
                      std::function<void(std::optional<AppWindows::RegionChoice>)> done) = 0;
    virtual void cancel() = 0;       // done(nullopt), если выделение открыто
    virtual void identify() = 0;     // номера на мониторах, исчезают сами
};

// Проверка и разметка снимка до сохранения.
class ShotEditorView {
public:
    static std::unique_ptr<ShotEditorView> create();
    virtual ~ShotEditorView() = default;
    virtual void open(PendingShot shot, std::function<void()> closed) = 0;
    virtual std::size_t unsaved() const = 0;     // окна, которые спросили бы «Закрыть без сохранения?»
    virtual void raise() = 0;                    // показать их поверх остальных окон
    virtual void suspend(bool hidden) = 0;       // блокировка сеанса: спрятать без потерь и вернуть
};

// «Скрыть участок»: маски ролика поверх кадра источника.
class MaskEditorView {
public:
    static std::unique_ptr<MaskEditorView> create();
    virtual ~MaskEditorView() = default;
    virtual void open(Image frame, GeometryKey geometry, MaskSet current,
                      std::function<void(std::optional<MaskSet>)> done) = 0;
    virtual void raise() = 0;                    // открытое окно поверх остальных, черновик не меняется
    virtual void settle() = 0;                   // закрыть отменой, если черновик не отличается от прежних масок
    virtual void suspend(bool hidden) = 0;       // блокировка сеанса: спрятать без потерь и вернуть
};

// «Проверить кадр»: предпросмотр кадра ролика перед «Продолжить» и для перекрытого окна.
class FrameCheckView {
public:
    static std::unique_ptr<FrameCheckView> create();
    virtual ~FrameCheckView() = default;
    // Открытое окно обновляется на месте. problem заменяет кадр текстом.
    virtual void show(Image image, std::wstring problem, bool activate) = 0;
    virtual bool isOpen() const = 0;
    virtual void close() = 0;
};

}  // namespace sk
