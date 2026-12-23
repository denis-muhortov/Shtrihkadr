// Сбой захвата: источник переоткрывается, пока не вернётся изображение, а запись ждёт пользователя.
#include <atomic>

#include "../../src/engine/record/recorder_hooks.h"
#include "record_harness.h"

using namespace sk;
using namespace rectest;

namespace {

// Отказ захвата по команде теста и управляемый исход повторного открытия.
struct Capture {
    std::atomic<bool> fail{false};     // один сбой на следующем обходе источника
    std::atomic<bool> blocked{false};  // повторное открытие не удаётся
    std::atomic<int> attempts{0};

    Capture() {
        recorderHooks().captureFailure = [this] {
            return fail.exchange(false) ? Error{ErrorCode::CaptureFailed} : Error{};
        };
        recorderHooks().beforeReopen = [this] {
            ++attempts;
            return blocked ? Error{ErrorCode::CaptureFailed} : Error{};
        };
    }
    ~Capture() { recorderHooks() = {}; }  // разрушается после рекордера: объявляется раньше него
};

}  // namespace

TEST(reopen_repeats_until_source_returns_and_waits_for_user) {
    const Dirs dirs("reopen-repeat");
    TestWindow window(80, 80, 480, 360);
    Capture capture;
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r) || !startRecording(h, r)) return;
    pause(800ms);
    capture.blocked = true;
    const auto broken = std::chrono::steady_clock::now();
    capture.fail = true;
    REQUIRE(h.waitPause(PauseReason::SourceStalled));
    CHECK(h.rec->resume().reject == RejectReason::SourceNotReady);
    CHECK(Harness::until([&] { return capture.attempts >= 2; }));  // одной попыткой дело не кончается
    const auto elapsed = std::chrono::steady_clock::now() - broken;
    CHECK(capture.attempts <= 1 + elapsed / 1900ms);  // и не чаще раза в пару секунд

    capture.blocked = false;
    CHECK(Harness::until([&] { return h.rec->status().resumeBlocker == RejectReason::None; }));
    CHECK(h.rec->status().state == SessionState::Paused);
    CHECK(h.rec->resume().accepted);
    CHECK(h.waitState(SessionState::Recording));
    pause(800ms);
    CHECK(h.rec->grabFrame(true, false, false).ok());
    const auto result = stopAndWait(h);
    if (result && !result->error) CHECK(seconds(result->duration) > 1.2);
}

TEST(reopen_keeps_manual_pause) {
    const Dirs dirs("reopen-manual");
    TestWindow window(80, 80, 480, 360);
    Capture capture;
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r) || !startRecording(h, r)) return;
    pause(600ms);
    CHECK(h.rec->pause().accepted);
    capture.blocked = true;
    capture.fail = true;
    CHECK(Harness::until([&] { return h.rec->status().resumeBlocker == RejectReason::SourceNotReady; }));
    CHECK(h.rec->status().pause == PauseReason::Manual);
    capture.blocked = false;
    CHECK(Harness::until([&] { return h.rec->status().resumeBlocker == RejectReason::None; }));
    CHECK(h.rec->status().state == SessionState::Paused);
    CHECK(h.rec->status().pause == PauseReason::Manual);
    stopAndWait(h);
}

TEST(reopen_window_closed_while_stalled_saves_recorded) {
    const Dirs dirs("reopen-closed");
    TestWindow window(80, 80, 480, 360);
    Capture capture;
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r) || !startRecording(h, r)) return;
    pause(1000ms);
    capture.blocked = true;
    capture.fail = true;
    REQUIRE(h.waitPause(PauseReason::SourceStalled));
    window.close();
    const auto result = h.waitResult();
    REQUIRE(result.has_value());
    CHECK(result->reason == StopReason::SourceClosed);
    CHECK(!result->error);
    CHECK(std::filesystem::exists(result->file));
}
