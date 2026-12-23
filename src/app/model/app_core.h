#pragma once
#include "../../engine/platform/win.h"  // первым: unknwn.h должен предшествовать C++/WinRT
#include "../../engine/shot/shot_context.h"

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Windows.Foundation.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

#include "../overlay/ink_controller.h"
#include "../shell/hotkey_registrar.h"
#include "../shell/system_events.h"
#include "../shell/tray.h"
#include "app_controller.h"
#include "work_queue.h"

namespace sk {

// Реализация AppController. Все поля принадлежат потоку интерфейса, кроме отмеченных.
// Методы разнесены по файлам: app_core (жизненный цикл, настройки), app_commands (команды и подписи),
// app_recording (ролик), app_masks (маски и рисование), app_shots (снимки), app_files (файлы,
// история, восстановление).
class AppCore final : public AppController {
public:
    void start(std::unique_ptr<AppWindows> windows, bool atLogin) override;
    void execute(Command command) override;
    bool canExecute(Command command) const override;

    const AppState& state() const override { return state_; }
    int subscribe(Listener listener) override;
    void unsubscribe(int token) override;

    const Settings& settings() const override { return settings_; }
    void updateSettings(const std::function<void(Settings&)>& change) override;
    void resetHotkeys() override;
    bool hotkeyBusy(HotkeyCommand command) const override { return hotkeys_ && hotkeys_->busy(command); }
    void suspendHotkeys(bool suspended) override;

    void selectSource(const CaptureTarget& target) override;
    SourceView describeSource(const CaptureTarget& target) const override;
    void selectInputDevice(const std::string& id) override;
    void selectOutputDevice(const std::string& id) override;
    void setGain(AudioFlow flow, float gain) override;

    std::filesystem::path folder(MediaKind kind) const override;
    const History& history() const override { return history_; }
    void openFile(const std::string& path) override;
    void revealFile(const std::string& path) override;
    void copyFile(const std::string& path) override;
    std::wstring renameFile(const std::string& path, const std::wstring& stem) override;
    void recycleFile(const std::string& path) override;
    void forgetFile(const std::string& path) override;
    void locateFile(const std::string& path, const std::filesystem::path& found) override;
    void clearHistory() override;
    void editCopy(const std::string& path) override;
    void discardRecovery(const UnfinishedSession& session) override;
    void retryRecovery(const UnfinishedSession& session, const std::filesystem::path& folder) override;
    void unfinished(std::function<void(std::vector<UnfinishedSession>)> done) override;

    void saveShot(Image image, std::function<void(bool)> done) override;
    void copyShot(const Image& image, std::function<void(bool)> done) override;

    AppWindows& windows() override { return *windows_; }
    InkController& ink() override { return *ink_; }
    ShotService* shots() override { return shotsReady_.load(); }
    void applyMasks(const MaskSet& masks) override;

    void background(std::function<void()> work, std::function<void()> done) override;
    void post(std::function<void()> action) override;
    void requestExit() override;

private:
    using Action = std::function<void()>;

    // app_core.cpp
    void connectSystem();
    void createServices();
    void showStartupCards();
    void notify(AppChange change);
    void refreshMode();
    void refreshAppearance();
    void refreshTray();
    void showTrayMenu(POINT at);
    void onHotkey(int index);
    void onSessionLocked(bool locked);
    void onDisplayChanged();
    void scheduleSave();
    void flush();
    void endSession();
    void quit();
    bool active() const { return state_.recorder.state != SessionState::Idle; }
    HWND owner() const;

    // app_recording.cpp
    void startRecording();
    void refreshSource();
    bool sourceReady(const Action& retry);     // показывает карточку, если источник недоступен
    RecordRequest makeRequest() const;
    void onChecked(RecordRequest request, Recorder::Readiness ready);
    void launch(RecordRequest request);
    void startFailed(const Error& error);
    void onNotice(Notice notice);
    void onFinished(RecordResult result);
    void onAborted(Error error);
    void rememberVideo(const RecordResult& result);
    void showSaved(const RecordResult& result);
    void showUnsaved(const RecordResult& result);
    void resumeRecording();
    void toggleMicrophone();
    void toggleSpeaker();
    void setMicrophone(bool on);
    void setSpeaker(bool on);

    // app_masks.cpp
    void editMasks();
    void openMaskEditor(Image frame, GeometryKey geometry);
    void confirmRemoveMasks();
    void removeMasks();
    bool masksMatchSource() const;
    void setDrawing(bool on);
    void beginService();   // выделение и редактор: рисование отпускает ввод, указатель не пишется
    void endService();

    // app_shots.cpp
    void shotCurrent();
    void shotOf(const CaptureTarget& target);
    void shotMonitor();
    void shotWindow();
    void shotRegion();
    void shotLastRegion();
    void finishShot(PendingShot shot);
    void openShotEditor(PendingShot shot);
    void shotFailed(const Error& error, const Action& retry);
    void withShots(std::function<void(ShotService&)> work);
    void syncShotContext();  // источник, маски и рисунки для снимков; вызывать при каждом их изменении
    void showShotSaved(const std::filesystem::path& file, std::shared_ptr<const Image> image);

    // app_files.cpp
    void setFolder(MediaKind kind, const std::filesystem::path& path);
    void useStandardFolder(MediaKind kind);
    bool cloudNotice(MediaKind kind, const Action& proceed);
    void folderProblem(MediaKind kind, const Error& error, const Action& retry);
    void chooseFolder(MediaKind kind, const Action& then);
    void remember(HistoryItem item);
    void offerRecovery();
    void recover(std::vector<UnfinishedSession> sessions, std::filesystem::path folder);
    void retryFragments(const std::filesystem::path& fragments, const std::filesystem::path& folder);
    void failFile(const Error& error);

    winrt::Microsoft::UI::Dispatching::DispatcherQueue queue_{nullptr};
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer tick_{nullptr};
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer saveTimer_{nullptr};
    std::vector<std::pair<int, Listener>> listeners_;
    int nextToken_ = 1;

    Settings settings_;
    History history_;
    AppState state_;
    MaskSet masks_;                       // проверенные маски выбранного источника
    std::shared_ptr<const std::vector<InkShape>> inkShapes_;
    int serviceDepth_ = 0;
    bool drawingHeld_ = false;            // рисование вернуть после выделения или редактора
    bool restart_ = false;                // «Начать заново»: новый отсчёт после отмены
    bool quitting_ = false;
    bool stopped_ = false;
    bool lowDiskShown_ = false;
    struct LastRegion { std::wstring device; RectI region; SizeI monitor; };
    std::optional<LastRegion> lastShotRegion_;
    unsigned maskRequest_ = 0;   // номер последнего открытия «Скрыть участок»
    RecordingFlag recordingFlag_;

    std::unique_ptr<Recorder> recorder_;
    std::unique_ptr<ShotService> shots_;          // создаёт и использует поток shotWork_
    std::atomic<ShotService*> shotsReady_{nullptr};
    std::mutex contextMutex_;
    ShotContext context_;                         // под contextMutex_
    std::unique_ptr<InkController> ink_;
    std::unique_ptr<AppWindows> windows_;
    std::unique_ptr<HotkeyRegistrar> hotkeys_;
    std::unique_ptr<Tray> tray_;
    std::unique_ptr<SystemEvents> events_;

    // Объявлены последними: потоки останавливаются раньше, чем исчезают объекты выше.
    std::unique_ptr<WorkQueue> shotWork_;   // момент снимка не должен ждать миниатюр
    std::unique_ptr<WorkQueue> longWork_;   // проверка перед стартом, восстановление
    std::unique_ptr<WorkQueue> fileWork_;   // оболочка Windows: корзина, Проводник
    std::unique_ptr<WorkQueue> viewWork_;   // миниатюры и отрисовка редакторов
};

}  // namespace sk
