#include "../check.h"

#include <string>

#include "../../src/core/session/session_machine.h"

using namespace sk;
using S = SessionState;
using A = SessionAction;
using P = PauseReason;
using R = RejectReason;

namespace {
SessionMachine inState(S state) {
    SessionMachine m;
    if (state == S::Idle) return m;
    m.start(3);
    if (state == S::Countdown) return m;
    m.countdownFinished();
    if (state == S::Starting) return m;
    m.firstFrame();
    if (state == S::Recording) return m;
    if (state == S::Paused) m.pause();
    else m.stop();
    return m;
}

struct Cell { S to; A action; bool accepted; };
constexpr Cell no(S s) { return {s, A::None, false}; }

struct Row {
    const char* name;
    Transition (*event)(SessionMachine&);
    Cell cells[6];  // Idle, Countdown, Starting, Recording, Paused, Saving
};

const Cell kDiscard{S::Idle, A::DiscardAll, true};
const Cell kFinalize{S::Saving, A::Finalize, true};
const Cell kSuspend{S::Paused, A::SuspendMedia, true};
const Cell kResume{S::Recording, A::ResumeMedia, true};
const Cell kOpen{S::Starting, A::OpenPipeline, true};
const Cell kStay{S::Paused, A::None, true};

#define IDLE no(S::Idle)
#define COUNT no(S::Countdown)
#define STARTING no(S::Starting)
#define REC no(S::Recording)
#define PAUSED no(S::Paused)
#define SAVING no(S::Saving)

const Row kTable[] = {
    {"start", [](SessionMachine& m) { return m.start(3); },
     {{S::Countdown, A::BeginCountdown, true}, COUNT, STARTING, REC, PAUSED, SAVING}},
    {"skipCountdown", [](SessionMachine& m) { return m.skipCountdown(); },
     {IDLE, kOpen, STARTING, REC, PAUSED, SAVING}},
    {"countdownFinished", [](SessionMachine& m) { return m.countdownFinished(); },
     {IDLE, kOpen, STARTING, REC, PAUSED, SAVING}},
    {"cancel", [](SessionMachine& m) { return m.cancel(); }, {IDLE, kDiscard, kDiscard, REC, PAUSED, SAVING}},
    {"pause", [](SessionMachine& m) { return m.pause(); }, {IDLE, COUNT, STARTING, kSuspend, PAUSED, SAVING}},
    {"resume", [](SessionMachine& m) { return m.resume(); }, {IDLE, COUNT, STARTING, REC, kResume, SAVING}},
    {"stop", [](SessionMachine& m) { return m.stop(); },
     {IDLE, kDiscard, kDiscard, kFinalize, kFinalize, SAVING}},
    {"togglePause", [](SessionMachine& m) { return m.togglePause(); },
     {IDLE, COUNT, STARTING, kSuspend, kResume, SAVING}},
    {"beginMaskEdit", [](SessionMachine& m) { return m.beginMaskEdit(); },
     {IDLE, COUNT, STARTING, kSuspend, kStay, SAVING}},
    {"firstFrame", [](SessionMachine& m) { return m.firstFrame(); },
     {IDLE, COUNT, {S::Recording, A::BeginMedia, true}, REC, PAUSED, SAVING}},
    {"interruptLocked", [](SessionMachine& m) { return m.interrupt(P::SessionLocked); },
     {IDLE, kDiscard, kDiscard, kSuspend, kStay, SAVING}},
    {"interruptSuspended", [](SessionMachine& m) { return m.interrupt(P::SystemSuspended); },
     {IDLE, kDiscard, kDiscard, kSuspend, kStay, SAVING}},
    {"interruptMinimized", [](SessionMachine& m) { return m.interrupt(P::SourceMinimized); },
     {IDLE, kDiscard, kDiscard, kSuspend, kStay, SAVING}},
    {"interruptStalled", [](SessionMachine& m) { return m.interrupt(P::SourceStalled); },
     {IDLE, {S::Countdown, A::None, true}, {S::Starting, A::None, true}, kSuspend, kStay, SAVING}},
    {"interruptGeometry", [](SessionMachine& m) { return m.interrupt(P::GeometryChanged); },
     {IDLE, {S::Countdown, A::None, true}, {S::Starting, A::None, true}, kSuspend, kStay, SAVING}},
    {"interruptMaskFailure", [](SessionMachine& m) { return m.interrupt(P::MaskFailure); },
     {IDLE, {S::Countdown, A::None, true}, {S::Starting, A::None, true}, kSuspend, kStay, SAVING}},
    {"interruptManual", [](SessionMachine& m) { return m.interrupt(P::Manual); },
     {IDLE, COUNT, STARTING, REC, PAUSED, SAVING}},
    {"fail", [](SessionMachine& m) { return m.fail(StopReason::DiskLow); },
     {IDLE, kDiscard, kDiscard, kFinalize, kFinalize, SAVING}},
    {"saved", [](SessionMachine& m) { return m.saved(); },
     {IDLE, COUNT, STARTING, REC, PAUSED, {S::Idle, A::None, true}}},
};
}  // namespace

TEST(session_full_transition_table) {
    const S states[] = {S::Idle, S::Countdown, S::Starting, S::Recording, S::Paused, S::Saving};
    for (const Row& row : kTable) {
        for (int i = 0; i < 6; ++i) {
            SessionMachine m = inState(states[i]);
            REQUIRE(m.state() == states[i]);
            const Transition t = row.event(m);
            const Cell& c = row.cells[i];
            const std::string where = std::string(row.name) + " из состояния " + std::to_string(i);
            const bool ok = t.accepted == c.accepted && t.from == states[i] && t.to == c.to &&
                            t.action == c.action && m.state() == c.to &&
                            (t.accepted ? t.reject == R::None : t.reject != R::None);
            ::sktest::report(ok, "ячейка таблицы", __FILE__, __LINE__, ok ? std::string{} : where);
        }
    }
}

TEST(session_zero_countdown_and_reasons) {
    SessionMachine m;
    CHECK(!m.active());
    const auto t = m.start(0);
    CHECK(t.to == S::Starting);
    CHECK(t.action == A::OpenPipeline);
    CHECK(m.active());
    m.firstFrame();
    CHECK(m.pauseReason() == P::None);
    m.pause();
    CHECK(m.pauseReason() == P::Manual);
    m.resume();
    CHECK(m.pauseReason() == P::None);
    m.stop();
    CHECK(m.stopReason() == StopReason::User);
    CHECK(m.pauseReason() == P::None);
}

TEST(session_second_stop_does_not_finalize_twice) {
    SessionMachine m = inState(S::Recording);
    CHECK(m.stop().action == A::Finalize);
    const auto again = m.stop();
    CHECK(!again.accepted);
    CHECK(again.action == A::None);
    CHECK(again.reject == R::WrongState);
    CHECK(m.fail(StopReason::SourceClosed).action == A::None);
    CHECK(m.stopReason() == StopReason::User);
}

TEST(session_fail_keeps_reason) {
    SessionMachine m = inState(S::Paused);
    CHECK(m.fail(StopReason::SourceClosed).action == A::Finalize);
    CHECK(m.stopReason() == StopReason::SourceClosed);
    m.saved();
    CHECK(m.stopReason() == StopReason::SourceClosed);
    m.start(0);
    CHECK(m.stopReason() == StopReason::None);
}

TEST(session_auto_pause_never_resumes_by_itself) {
    SessionMachine m = inState(S::Recording);
    m.interrupt(P::SessionLocked);
    CHECK(m.pauseReason() == P::SessionLocked);
    CHECK(m.resumeBlocker() == R::Locked);
    CHECK(m.resume().reject == R::Locked);
    m.clearObstacle(P::SessionLocked);
    CHECK(m.state() == S::Paused);
    CHECK(m.resumeBlocker() == R::None);
    CHECK(m.resume().action == A::ResumeMedia);
}

TEST(session_interrupt_on_manual_pause_remembers_obstacle) {
    SessionMachine m = inState(S::Paused);
    m.interrupt(P::SourceMinimized);
    CHECK(m.pauseReason() == P::Manual);
    CHECK(m.sourceMinimized());  // панель предлагает развернуть окно и на ручной паузе
    CHECK(m.resume().reject == R::SourceNotReady);
    m.clearObstacle(P::SourceMinimized);
    CHECK(!m.sourceMinimized());
    CHECK(m.state() == S::Paused);
    CHECK(m.pauseReason() == P::Manual);
    CHECK(m.resume().accepted);
}

TEST(session_each_obstacle_is_cleared_separately) {
    SessionMachine m = inState(S::Recording);
    m.interrupt(P::GeometryChanged);
    m.interrupt(P::MaskFailure);
    m.interrupt(P::SystemSuspended);
    CHECK(m.pauseReason() == P::GeometryChanged);
    m.clearObstacle(P::GeometryChanged);
    CHECK(m.pauseReason() != P::GeometryChanged);
    CHECK(m.resume().reject == R::Locked);
    m.clearObstacle(P::SystemSuspended);
    CHECK(m.resume().reject == R::MasksNotVerified);
    CHECK(m.pauseReason() == P::MaskFailure);
    m.clearObstacle(P::MaskFailure);
    CHECK(m.resume().accepted);
}

TEST(session_mask_edit_blocks_resume_until_end) {
    SessionMachine m = inState(S::Recording);
    CHECK(m.beginMaskEdit().action == A::SuspendMedia);
    CHECK(m.pauseReason() == P::MaskEdit);
    CHECK(m.resume().reject == R::MasksNotVerified);
    CHECK(!m.beginMaskEdit().accepted);
    m.endMaskEdit();
    CHECK(m.state() == S::Paused);
    CHECK(m.resume().accepted);

    m.pause();
    CHECK(m.beginMaskEdit().accepted);
    CHECK(m.togglePause().reject == R::MasksNotVerified);
    m.endMaskEdit();
    CHECK(m.state() == S::Paused);
    CHECK(m.togglePause().accepted);
}

TEST(session_obstacle_delays_first_frame) {
    SessionMachine m = inState(S::Starting);
    m.interrupt(P::GeometryChanged);
    const auto blocked = m.firstFrame();
    CHECK(!blocked.accepted);
    CHECK(blocked.reject == R::MasksNotVerified);
    CHECK(m.state() == S::Starting);
    m.clearObstacle(P::GeometryChanged);
    CHECK(m.firstFrame().action == A::BeginMedia);
}

TEST(session_new_session_forgets_old_obstacles) {
    SessionMachine m = inState(S::Recording);
    m.interrupt(P::SourceStalled);
    m.beginMaskEdit();
    m.stop();
    m.saved();
    m.start(0);
    m.firstFrame();
    m.pause();
    CHECK(m.resumeBlocker() == R::None);
    CHECK(m.resume().accepted);
}
