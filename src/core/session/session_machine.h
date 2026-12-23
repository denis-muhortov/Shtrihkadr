#pragma once
#include <cstdint>

namespace sk {

enum class SessionState : std::uint8_t {
    Idle,
    Countdown,   // файла ещё нет
    Starting,    // ждём первый принятый кадр
    Recording,
    Paused,      // причина в PauseReason
    Saving,      // повторный «Стоп» исключён
};

enum class PauseReason : std::uint8_t {
    None,
    Manual,
    MaskEdit,         // «Пауза для проверки»: пользователь правит маски ролика
    GeometryChanged,  // размер, масштаб или ориентация изменились при активных масках
    MaskFailure,
    SourceMinimized,
    SourceStalled,    // подтверждённая ошибка захвата; статичная картинка сюда не относится
    SessionLocked,
    SystemSuspended,
};

enum class StopReason : std::uint8_t {
    None, User, SourceClosed, DisplayRemoved, DiskLow, DiskLost, EncoderFailed, AppExit,
};

enum class SessionAction : std::uint8_t {
    None,
    BeginCountdown,
    OpenPipeline,    // запустить захват и ждать первый кадр
    DiscardAll,      // отмена до первого кадра: файлов не остаётся
    BeginMedia,      // первый кадр принят, таймер пошёл
    SuspendMedia,
    ResumeMedia,
    Finalize,        // собрать MP4 из принятого
};

enum class RejectReason : std::uint8_t {
    None,
    WrongState,        // повторная или неуместная команда: молча игнорируется
    SourceNotReady,
    MasksNotVerified,
    Locked,
};

struct Transition {
    bool accepted = false;
    SessionState from = SessionState::Idle;
    SessionState to = SessionState::Idle;
    SessionAction action = SessionAction::None;
    RejectReason reject = RejectReason::None;
};

// Единственный источник состояния для панели, трея и горячих клавиш. Не потокобезопасен:
// вызывается под мьютексом рекордера.
class SessionMachine {
public:
    SessionState state() const { return state_; }
    PauseReason pauseReason() const { return pause_; }
    StopReason stopReason() const { return stop_; }
    bool active() const { return state_ != SessionState::Idle; }

    // Команды пользователя.
    Transition start(int countdownSeconds);  // только из Idle
    Transition skipCountdown();              // «Начать сразу»
    Transition countdownFinished();
    Transition cancel();                     // отсчёт или ожидание первого кадра → без файла
    Transition pause();
    Transition resume();                     // отклоняется, пока источник, маски или сеанс не готовы
    Transition stop();                       // Recording/Paused → Saving; до первого кадра = cancel
    Transition togglePause();

    // Маски ролика.
    Transition beginMaskEdit();              // Recording → Paused(MaskEdit); на паузе помечает проверку
    void endMaskEdit();                      // «Применить» или «Отмена»: пауза остаётся до resume()

    // События движка.
    Transition firstFrame();
    Transition interrupt(PauseReason reason);  // автоматическая пауза; на ручной паузе запоминает препятствие
    // Источник вернулся, сеанс разблокирован, маски проверены. pauseReason() остаётся прежней, чтобы
    // интерфейс объяснил, чего ждала запись; можно ли продолжить, говорит resumeBlocker().
    void clearObstacle(PauseReason reason);
    Transition fail(StopReason reason);        // закрытие источника, диск, кодировщик → Finalize
    Transition saved();                        // Saving → Idle (успех или ошибка сборки)

    // Есть ли причина, по которой «Продолжить» сейчас недоступно.
    RejectReason resumeBlocker() const;
    // Окно свёрнуто, даже если пауза началась по другой причине: его можно развернуть с панели.
    bool sourceMinimized() const { return has(PauseReason::SourceMinimized); }

private:
    Transition move(SessionState to, SessionAction action);
    Transition reject(RejectReason reason) const;
    void forget();    // новый сеанс не наследует препятствия прежнего
    void refresh();   // пересчитать флаги блокировки по набору препятствий
    bool has(PauseReason reason) const;

    SessionState state_ = SessionState::Idle;
    PauseReason pause_ = PauseReason::None;
    StopReason stop_ = StopReason::None;
    bool sourceBlocked_ = false;
    bool masksBlocked_ = false;
    bool locked_ = false;
    bool maskEditing_ = false;
    std::uint16_t obstacles_ = 0;  // бит на каждый PauseReason: снимаются они по одному
};

}  // namespace sk
