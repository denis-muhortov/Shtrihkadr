#pragma once
#include <filesystem>
#include <functional>
#include <memory>

#include "../../core/files/history.h"
#include "../../core/files/save_paths.h"
#include "../../engine/audio/audio_devices.h"
#include "../../engine/record/recovery.h"
#include "../../engine/shot/shot_service.h"
#include "app_types.h"

namespace sk {

class InkController;  // overlay/ink_controller.h

// Создание окон. Реализует shell/window_host.cpp; контроллер не знает о XAML-классах.
class AppWindows {
public:
    virtual ~AppWindows() = default;

    virtual void showPanel(bool activate) = 0;
    virtual void hidePanel() = 0;
    virtual void leavePanel() = 0;                       // ввод возвращается окну, с которым работали до панели
    virtual void showSourcePicker() = 0;                 // вкладки «Экран», «Окно», «Область»
    virtual void closePopups() = 0;                      // меню панели и выбор источника
    virtual void showCard(CardContent card) = 0;
    virtual void closeCard(const std::string& tag) = 0;
    virtual void showSettings(int section) = 0;          // индекс раздела, см. SettingsSection
    virtual void showHistory() = 0;
    virtual void showHelp() = 0;
    virtual void showPalette(bool visible) = 0;          // инструменты рисования над панелью

    // Выделение области. frozen — стоп-кадры для снимка; пусто — выбор области видео на живом экране.
    // done вызывается ровно один раз; nullopt — отмена.
    struct RegionChoice { std::wstring monitorDevice; RectI region; };
    virtual void pickRegion(std::vector<FrozenMonitor> frozen, std::optional<RegionChoice> last,
                            std::function<void(std::optional<RegionChoice>)> done) = 0;
    virtual void pickMonitor(std::function<void(std::optional<std::wstring>)> done) = 0;
    virtual void pickWindow(std::function<void(HWND)> done) = 0;   // nullptr — отмена
    virtual void identifyMonitors() = 0;

    // Редактор снимка. Подтверждение вызывает saveShot или copyShot контроллера; закрытие освобождает
    // кадр и ровно один раз вызывает closed.
    virtual void editShot(PendingShot shot, std::function<void()> closed) = 0;
    // Окно «Скрыть участок»: маски ролика на живом или свежем кадре источника.
    virtual void editVideoMasks(Image frame, GeometryKey geometry, MaskSet current,
                                std::function<void(std::optional<MaskSet>)> done) = 0;
    // Черновик масок открыт: поднять окно, не меняя его. settle — ролик закончен: закрыть окно, если
    // в черновике нет отличий от действующих масок.
    virtual void raiseMaskEditor() = 0;
    virtual void settleMaskEditor() = 0;
    // Снимки в открытых редакторах, которые пропадут при выходе: несохранённый кадр или правки.
    virtual std::size_t unsavedShots() const = 0;
    virtual void raiseShotEditors() = 0;
    // «Проверить кадр»: что увидит зритель. Маски, рисунки и указатель уже в кадре. problem — почему кадра
    // нет, тогда image пуст. activate == false: окно появляется, не отбирая фокус.
    virtual void showFrameCheck(Image image, std::wstring problem, bool activate) = 0;
    virtual bool frameCheckOpen() const = 0;
    virtual void closeFrameCheck() = 0;
    // Блокировка сеанса или сон: выбор и предпросмотр закрываются, редакторы прячутся вместе с черновиками
    // и возвращаются потом.
    virtual void setAway(bool away) = 0;
    virtual HWND panelHandle() const = 0;
    virtual RectI panelRect() const = 0;  // видимая карточка панели в физических пикселях; пусто, если скрыта
};

enum class SettingsSection : int { General, Storage, Recording, Audio, Shots, Look, Keys, Data };

// Прикладная логика в потоке интерфейса. Долгие операции уходят в фоновые потоки, результат
// возвращается через DispatcherQueue.
class AppController {
public:
    static AppController& instance();
    virtual ~AppController() = default;

    virtual void start(std::unique_ptr<AppWindows> windows, bool atLogin) = 0;
    virtual void execute(Command command) = 0;
    virtual bool canExecute(Command command) const = 0;

    virtual const AppState& state() const = 0;
    using Listener = std::function<void(AppChange)>;
    virtual int subscribe(Listener listener) = 0;       // сразу вызывается с AppChange::All
    virtual void unsubscribe(int token) = 0;

    // Настройки применяются сразу и сохраняются с задержкой. Параметры видео — со следующей записи.
    virtual const Settings& settings() const = 0;
    virtual void updateSettings(const std::function<void(Settings&)>& change) = 0;
    virtual void resetHotkeys() = 0;
    // Состояние регистрации: true — сочетание занято другой программой.
    virtual bool hotkeyBusy(HotkeyCommand command) const = 0;
    virtual void suspendHotkeys(bool suspended) = 0;    // пока пользователь вводит новое сочетание

    virtual void selectSource(const CaptureTarget& target) = 0;
    // Почему «Снять текущий кадр» сейчас невозможен: «окно свёрнуто»; пусто — можно. Источник проверяется заново,
    // поэтому вызывать перед открытием меню, а не на каждом обновлении.
    virtual std::wstring currentShotBlocker() = 0;
    virtual SourceView describeSource(const CaptureTarget& target) const = 0;
    virtual void selectInputDevice(const std::string& id) = 0;
    virtual void selectOutputDevice(const std::string& id) = 0;
    virtual void setGain(AudioFlow flow, float gain) = 0;

    // Папки и файлы.
    virtual std::filesystem::path folder(MediaKind kind) const = 0;
    virtual const History& history() const = 0;
    virtual void openFile(const std::string& path) = 0;
    virtual void revealFile(const std::string& path) = 0;
    virtual void copyFile(const std::string& path) = 0;
    virtual std::wstring renameFile(const std::string& path, const std::wstring& stem) = 0;  // текст ошибки или пусто
    virtual void recycleFile(const std::string& path) = 0;     // подтверждение запрашивает интерфейс
    virtual void forgetFile(const std::string& path) = 0;
    virtual void locateFile(const std::string& path, const std::filesystem::path& found) = 0;
    virtual void clearHistory() = 0;
    virtual void editCopy(const std::string& path) = 0;        // «Разметить копию» снимка
    virtual void discardRecovery(const UnfinishedSession& session) = 0;  // в корзину, после подтверждения
    virtual void retryRecovery(const UnfinishedSession& session, const std::filesystem::path& folder) = 0;
    virtual void unfinished(std::function<void(std::vector<UnfinishedSession>)> done) = 0;

    // Снимок после подтверждения в редакторе. done(true) — можно закрывать окно.
    virtual void saveShot(Image image, std::function<void(bool)> done) = 0;
    virtual void copyShot(const Image& image, std::function<void(bool)> done) = 0;

    virtual AppWindows& windows() = 0;
    virtual void setPopup(PanelPopup popup, bool open) = 0;    // закрытие чужого раскрытого не меняет состояния
    virtual InkController& ink() = 0;
    virtual ShotService* shots() = 0;
    virtual void applyMasks(const MaskSet& masks) = 0;

    // Асинхронная работа: work в фоновом потоке (MTA), done в потоке интерфейса.
    virtual void background(std::function<void()> work, std::function<void()> done) = 0;
    // То же для обращений к чужим путям: недоступная сетевая папка не должна задерживать отрисовку.
    virtual void backgroundFiles(std::function<void()> work, std::function<void()> done) = 0;
    // Новый кадр в уже открытое окно «Проверить кадр». Повтор до ответа на прежний запрос пропускается.
    virtual void refreshFrameCheck() = 0;
    virtual void post(std::function<void()> action) = 0;

    // Завершение с учётом активной записи: «Остановить и сохранить» или «Отмена».
    virtual void requestExit() = 0;
};

inline AppController& app() { return AppController::instance(); }

}  // namespace sk
