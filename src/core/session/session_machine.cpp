#include "session_machine.h"

namespace sk {
namespace {

std::uint16_t bitOf(PauseReason reason) {
    return static_cast<std::uint16_t>(1u << static_cast<unsigned>(reason));
}

// Ручные причины — не препятствия: их снимают команды пользователя.
bool isObstacle(PauseReason reason) {
    return reason != PauseReason::None && reason != PauseReason::Manual && reason != PauseReason::MaskEdit;
}

// До первого кадра эти события отменяют запуск: начинать запись без пользователя нельзя.
bool cancelsStartup(PauseReason reason) {
    return reason == PauseReason::SessionLocked || reason == PauseReason::SystemSuspended ||
           reason == PauseReason::SourceMinimized;
}

}  // namespace

Transition SessionMachine::move(SessionState to, SessionAction action) {
    const Transition t{true, state_, to, action, RejectReason::None};
    state_ = to;
    if (to != SessionState::Paused) pause_ = PauseReason::None;
    if (to == SessionState::Idle || to == SessionState::Saving) forget();
    return t;
}

Transition SessionMachine::reject(RejectReason reason) const {
    return {false, state_, state_, SessionAction::None, reason};
}

void SessionMachine::forget() {
    obstacles_ = 0;
    maskEditing_ = false;
    refresh();
}

bool SessionMachine::has(PauseReason reason) const { return (obstacles_ & bitOf(reason)) != 0; }

void SessionMachine::refresh() {
    sourceBlocked_ = has(PauseReason::SourceMinimized) || has(PauseReason::SourceStalled);
    masksBlocked_ = has(PauseReason::GeometryChanged) || has(PauseReason::MaskFailure);
    locked_ = has(PauseReason::SessionLocked) || has(PauseReason::SystemSuspended);
}

RejectReason SessionMachine::resumeBlocker() const {
    if (locked_) return RejectReason::Locked;
    if (sourceBlocked_) return RejectReason::SourceNotReady;
    if (masksBlocked_ || maskEditing_) return RejectReason::MasksNotVerified;
    return RejectReason::None;
}

Transition SessionMachine::start(int countdownSeconds) {
    if (state_ != SessionState::Idle) return reject(RejectReason::WrongState);
    forget();
    stop_ = StopReason::None;
    if (countdownSeconds > 0) return move(SessionState::Countdown, SessionAction::BeginCountdown);
    return move(SessionState::Starting, SessionAction::OpenPipeline);
}

Transition SessionMachine::skipCountdown() { return countdownFinished(); }

Transition SessionMachine::countdownFinished() {
    if (state_ != SessionState::Countdown) return reject(RejectReason::WrongState);
    return move(SessionState::Starting, SessionAction::OpenPipeline);
}

Transition SessionMachine::cancel() {
    if (state_ != SessionState::Countdown && state_ != SessionState::Starting) return reject(RejectReason::WrongState);
    return move(SessionState::Idle, SessionAction::DiscardAll);
}

Transition SessionMachine::pause() {
    if (state_ != SessionState::Recording) return reject(RejectReason::WrongState);
    pause_ = PauseReason::Manual;
    return move(SessionState::Paused, SessionAction::SuspendMedia);
}

Transition SessionMachine::resume() {
    if (state_ != SessionState::Paused) return reject(RejectReason::WrongState);
    const RejectReason blocker = resumeBlocker();
    if (blocker != RejectReason::None) return reject(blocker);
    return move(SessionState::Recording, SessionAction::ResumeMedia);
}

Transition SessionMachine::stop() {
    if (state_ == SessionState::Countdown || state_ == SessionState::Starting) return cancel();
    if (state_ != SessionState::Recording && state_ != SessionState::Paused) return reject(RejectReason::WrongState);
    stop_ = StopReason::User;
    return move(SessionState::Saving, SessionAction::Finalize);
}

Transition SessionMachine::togglePause() {
    if (state_ == SessionState::Paused) return resume();
    return pause();
}

Transition SessionMachine::beginMaskEdit() {
    if (maskEditing_) return reject(RejectReason::WrongState);
    if (state_ == SessionState::Recording) {
        maskEditing_ = true;
        pause_ = PauseReason::MaskEdit;
        return move(SessionState::Paused, SessionAction::SuspendMedia);
    }
    if (state_ != SessionState::Paused) return reject(RejectReason::WrongState);
    maskEditing_ = true;
    return move(SessionState::Paused, SessionAction::None);
}

void SessionMachine::endMaskEdit() { maskEditing_ = false; }

Transition SessionMachine::firstFrame() {
    if (state_ != SessionState::Starting) return reject(RejectReason::WrongState);
    const RejectReason blocker = resumeBlocker();
    if (blocker != RejectReason::None) return reject(blocker);
    return move(SessionState::Recording, SessionAction::BeginMedia);
}

Transition SessionMachine::interrupt(PauseReason reason) {
    if (!isObstacle(reason) || state_ == SessionState::Idle || state_ == SessionState::Saving) {
        return reject(RejectReason::WrongState);
    }
    const bool starting = state_ == SessionState::Countdown || state_ == SessionState::Starting;
    if (starting && cancelsStartup(reason)) return move(SessionState::Idle, SessionAction::DiscardAll);

    obstacles_ = static_cast<std::uint16_t>(obstacles_ | bitOf(reason));
    refresh();
    if (starting) return move(state_, SessionAction::None);
    if (state_ == SessionState::Recording) {
        pause_ = reason;
        return move(SessionState::Paused, SessionAction::SuspendMedia);
    }
    // Ручную паузу событие не подменяет; уже снятая автоматическая причина уступает новой.
    if (isObstacle(pause_) && !has(pause_)) pause_ = reason;
    return move(SessionState::Paused, SessionAction::None);
}

void SessionMachine::clearObstacle(PauseReason reason) {
    if (!isObstacle(reason)) return;
    obstacles_ = static_cast<std::uint16_t>(obstacles_ & ~bitOf(reason));
    refresh();
    if (state_ != SessionState::Paused || pause_ != reason) return;
    // Панель должна называть то, что всё ещё мешает продолжить.
    for (auto i = static_cast<unsigned>(PauseReason::GeometryChanged);
         i <= static_cast<unsigned>(PauseReason::SystemSuspended); ++i) {
        const auto other = static_cast<PauseReason>(i);
        if (has(other)) {
            pause_ = other;
            return;
        }
    }
}

Transition SessionMachine::fail(StopReason reason) {
    if (state_ == SessionState::Countdown || state_ == SessionState::Starting) {
        stop_ = reason;
        return move(SessionState::Idle, SessionAction::DiscardAll);
    }
    if (state_ != SessionState::Recording && state_ != SessionState::Paused) return reject(RejectReason::WrongState);
    stop_ = reason;
    return move(SessionState::Saving, SessionAction::Finalize);
}

Transition SessionMachine::saved() {
    if (state_ != SessionState::Saving) return reject(RejectReason::WrongState);
    return move(SessionState::Idle, SessionAction::None);
}

}  // namespace sk
