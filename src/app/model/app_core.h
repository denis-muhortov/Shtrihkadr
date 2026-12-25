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

// На что пользователь уже согласился в карточках перед стартом.
struct Consent {
    bool lowDisk = false;
    bool heavyVideo = false;
};

// Реализация AppController. Все поля принадлежат потоку интерфейса, кроме отмеченных.
// Методы разнесены по файлам: app_core (запуск, события, настройки), app_welcome (карточки запуска), app_exit (завершение),
// app_commands (команды и подписи), app_start (до первого кадра), app_recording (источник и ролик),
// app_audio, app_masks (маски, рисование, проверка кадра), app_shots (снимки), app_held (снимки без файла),
// app_files (папки, история, восстановление).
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
    void setPopup(PanelPopup popup, bool open) override;

    void selectSource(const CaptureTarget& target) override;
    std::wstring currentShotBlocker() override;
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
    void backgroundFiles(std::function<void()> work, std::function<void()> done) override;
    void refreshFrameCheck() override;
    void post(std::function<void()> action) override;
    void requestExit() override;

private:
    using Action = std::function<void()>;

    // app_core.cpp
    void connectSystem();
    void createServices();
    void notify(AppChange change);
    void refreshMode();
    void refreshAppearance();
    void refreshTray();
    void setCompact(bool on);
    void revealPanel();
    void readRecorder();
    void showTrayMenu(POINT at);
    void onHotkey(int index);
    void setAway(bool& reason, bool on);
    void onDisplayChanged();
    void scheduleSave();
    void flush();
    bool active() const { return state_.recorder.state != SessionState::Idle; }
    HWND owner() const;

    // app_welcome.cpp
    void showStartupCards();
    void showPanelCards();         // первая подсказка, автозапуск и занятые сочетания: вместе с панелью

    // app_exit.cpp
    std::size_t heldShots() const;  // снимки, которые есть только в памяти
    void leave();
    void workDone();                // вызывать, когда закончилось сохранение снимка или сборка
    void endSession();
    void quit();

    // app_start.cpp
    void startRecording(Consent consent = {});
    bool sourceReady(const Action& retry);     // показывает карточку, если источник недоступен
    RecordRequest makeRequest() const;
    void askMasksAgain();
    void onChecked(const RecordRequest& checked, const Recorder::Readiness& ready, Consent consent);
    bool offerLighterVideo(const Recorder::Readiness& ready, Consent consent);
    void startInterrupted();
    void launch(Consent consent);
    void startFailed(const Error& error);

    // app_recording.cpp
    void refreshSource();
    void restoreSource();      // развернуть свёрнутое окно источника
    void onNotice(Notice notice);
    void onFinished(RecordResult result);
    void onAborted(Error error);
    void rememberVideo(const RecordResult& result);
    static bool complete(const RecordResult& result);  // ролик собран целиком, фрагментов не осталось
    // leaving: программа собиралась закрыться. Неполный результат выход отменяет.
    void showResult(const RecordResult& result, bool leaving);
    CardContent savedCard(const RecordResult& result);
    CardContent unassembledCard(const RecordResult& result);
    CardAction openFragments(const std::filesystem::path& fragments);
    void resumeRecording();

    // app_audio.cpp
    void toggleMicrophone();
    void toggleSpeaker();
    void noticeWindowAudio();
    void setMicrophone(bool on);
    void setSpeaker(bool on);

    // app_masks.cpp
    void editMasks();
    void finishMasksFirst();
    void openMaskEditor(Image frame, GeometryKey geometry);
    void confirmRemoveMasks();
    void removeMasks();
    bool masksMatchSource() const;
    void setDrawing(bool on);
    void beginService();   // выделение и редактор: рисование отпускает ввод, указатель не пишется
    void endService();
    void checkFrame(bool open, bool activate);  // open == false: только обновить открытое окно
    void offerFrameCheck();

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
    void withShots(std::function<void(ShotService&)> work, Action failed = {});
    void syncShotContext();  // источник, маски и рисунки для снимков; вызывать при каждом их изменении

    // app_held.cpp
    bool roomForShot();
    void showReviews();
    void openReview();
    // copies — значение copies_ в момент запроса: запись, дошедшая позже новой копии, буфер уже не трогает.
    void storeShot(std::shared_ptr<const Image> image, std::function<void(bool)> done, std::uint64_t copies);
    void showUnsaved(const Error& error);
    void saveUnsaved();
    void showShotSaved(const std::filesystem::path& file, std::shared_ptr<const Image> image);

    // app_files.cpp
    void setFolder(MediaKind kind, const std::filesystem::path& path);
    void useStandardFolder(MediaKind kind);
    struct FolderAsk {
        MediaKind kind;
        const char* tag;
        Action proceed;          // папка выбрана или подтверждена
        Action discard;          // задано: карточка держит единственную копию и сама не закрывается
        std::wstring note;
        std::wstring discardText = L"Удалить снимок";
    };
    std::optional<bool> cloudFolder(MediaKind kind) const;  // пусто — спрашивать не о чем; true — сеть
    bool cloudNotice(const FolderAsk& ask);
    void folderProblem(const FolderAsk& ask, const Error& error);
    void showFolderCard(CardContent card, const FolderAsk& ask);
    void chooseFolder(MediaKind kind, const Action& then);
    CardAction folderAction(const wchar_t* title, MediaKind kind, std::string tag, Action then);
    void remember(HistoryItem item);
    void offerRecovery();
    void recover(std::vector<UnfinishedSession> sessions, std::filesystem::path folder);
    void retryFragments(const std::filesystem::path& fragments, const std::filesystem::path& folder);
    void failFile(const Error& error);

    winrt::Microsoft::UI::Dispatching::DispatcherQueue queue_{nullptr};
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer tick_{nullptr};
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer saveTimer_{nullptr};
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer restoreTimer_{nullptr};  // после «Развернуть»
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
    Consent launched_;                    // с чем согласились перед идущим отсчётом
    bool quitting_ = false;
    bool stopped_ = false;
    bool lowDiskShown_ = false;
    struct LastRegion { std::wstring device; RectI region; SizeI monitor; };
    std::optional<LastRegion> lastShotRegion_;
    bool maskEditing_ = false;            // окно «Скрыть участок» открыто или готовится
    bool regionPicking_ = false;
    bool sourceBlocked_ = false;          // источник был недоступен: после возврата показать кадр
    bool frameBusy_ = false, frameOpen_ = false, frameActivate_ = false;  // запросы «Проверить кадр»
    std::vector<std::shared_ptr<PendingShot>> reviews_;    // ждут «Проверить», по порядку съёмки
    struct UnsavedShot { std::shared_ptr<const Image> image; std::uint64_t copies; };
    std::vector<UnsavedShot> unsaved_;    // ждут папку; copies — значение copies_ при съёмке
    std::uint64_t copies_ = 0;            // сколько раз в буфер клали снимок: старое его не заменяет
    int saving_ = 0;                      // снимки, которые пишутся на диск
    int shotEditors_ = 0;                 // открытые редакторы снимков
    bool drawingBeforeShot_ = false;      // рисование вернуть, когда закроется последний из них
    int startEpoch_ = 0;                  // растёт при блокировке и сне: проверка до них старт не разрешает
    bool locked_ = false, asleep_ = false;
    bool panelCardsDue_ = true;           // показать при первом появлении панели
    int recovering_ = 0;
    bool exitWhenDone_ = false;
    std::mutex finishedMutex_;
    std::shared_ptr<RecordResult> finished_;               // под finishedMutex_, до обработки в onFinished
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
    std::unique_ptr<WorkQueue> longWork_;   // проверка перед стартом, кадр для масок и предпросмотра
    std::unique_ptr<WorkQueue> recoverWork_;  // сборка после сбоя: минуты
    std::unique_ptr<WorkQueue> fileWork_;   // оболочка Windows: корзина, Проводник
    std::unique_ptr<WorkQueue> viewWork_;   // миниатюры и отрисовка редакторов
    std::unique_ptr<WorkQueue> diskWork_;   // чужие пути: сетевая папка может отвечать долго
};

}  // namespace sk
