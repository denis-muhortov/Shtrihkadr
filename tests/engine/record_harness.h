#pragma once
// Общая обвязка тестов записи и восстановления: временные папки, события рекордера, ожидания.
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "../../src/engine/record/recorder.h"
#include "../check.h"
#include "test_window.h"

namespace rectest {

using namespace std::chrono_literals;

struct Dirs {
    std::filesystem::path video;
    std::filesystem::path app;

    explicit Dirs(const char* name) {
        const auto root = std::filesystem::temp_directory_path() / "sk-tests" / name;
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
        std::filesystem::create_directories(root, ec);
        video = root / "video";
        app = root / "app";
    }
    // Ролики не остаются: в них мог попасть звук компьютера, на котором запущены тесты.
    ~Dirs() {
        std::error_code ec;
        std::filesystem::remove_all(video.parent_path(), ec);
    }
    Dirs(const Dirs&) = delete;
    Dirs& operator=(const Dirs&) = delete;
};

inline std::size_t countFiles(const std::filesystem::path& folder, const char* extension = nullptr) {
    std::size_t count = 0;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_regular_file(ec) && (!extension || it->path().extension() == extension)) ++count;
    }
    return count;
}

inline void pause(std::chrono::milliseconds time) { std::this_thread::sleep_for(time); }

inline double seconds(sk::Ticks ticks) { return static_cast<double>(ticks) / static_cast<double>(sk::kTicksPerSecond); }

class Harness {
public:
    Harness() {
        sk::RecorderEvents events;
        events.finished = [this](sk::RecordResult result) {
            const std::lock_guard lock(mutex_);
            results_.push_back(std::move(result));
            arrived_.notify_all();
        };
        events.aborted = [this](sk::Error error) {
            const std::lock_guard lock(mutex_);
            aborted_.push_back(error);
            arrived_.notify_all();
        };
        rec = sk::Recorder::create(std::move(events));
    }

    template <class F>
    static bool until(F&& condition, std::chrono::milliseconds limit = 8s) {
        const auto deadline = std::chrono::steady_clock::now() + limit;
        while (std::chrono::steady_clock::now() < deadline) {
            if (condition()) return true;
            pause(20ms);
        }
        return condition();
    }
    bool waitState(sk::SessionState state) {
        return until([&] { return rec->status().state == state; });
    }
    bool waitPause(sk::PauseReason reason) {
        return until([&] {
            const auto s = rec->status();
            return s.state == sk::SessionState::Paused && s.pause == reason;
        });
    }
    std::optional<sk::RecordResult> waitResult() {
        std::unique_lock lock(mutex_);
        if (!arrived_.wait_for(lock, 30s, [this] { return !results_.empty(); })) return std::nullopt;
        sk::RecordResult result = std::move(results_.front());
        results_.erase(results_.begin());
        return result;
    }
    std::optional<sk::Error> waitAborted() {
        std::unique_lock lock(mutex_);
        if (!arrived_.wait_for(lock, 10s, [this] { return !aborted_.empty(); })) return std::nullopt;
        const sk::Error error = aborted_.front();
        aborted_.erase(aborted_.begin());
        return error;
    }
    std::size_t pendingResults() {
        const std::lock_guard lock(mutex_);
        return results_.size();
    }

private:
    std::mutex mutex_;
    std::condition_variable arrived_;
    std::vector<sk::RecordResult> results_;
    std::vector<sk::Error> aborted_;

public:
    std::unique_ptr<sk::Recorder> rec;  // последним: разрушается раньше очередей событий
};

inline sk::RecordRequest request(HWND window, const Dirs& dirs) {
    sk::RecordRequest r;
    r.target = sk::CaptureTarget::ofWindow(window);
    r.folder = dirs.video;
    r.sessions = dirs.app;
    r.video.countdown = 0;
    return r;
}

// false — на этой машине записывать нечем (нет WGC или кодеков): тест пропускается.
inline bool ready(Harness& h, const sk::RecordRequest& r) {
    CHECK(h.rec != nullptr);
    if (!h.rec) return false;
    const auto readiness = h.rec->check(r);
    const sk::ErrorCode code = readiness.error.code;
    if (code == sk::ErrorCode::NotSupported || code == sk::ErrorCode::MediaMissing ||
        code == sk::ErrorCode::CaptureDenied || code == sk::ErrorCode::EncoderUnavailable) {
        std::printf("  ПРОПУСК: запись недоступна (%s, %08X)\n", sk::errorName(code),
                    static_cast<unsigned>(readiness.error.native));
        return false;
    }
    CHECK_EQ(std::string(sk::errorName(code)), std::string("None"));
    return code == sk::ErrorCode::None;
}

inline bool startRecording(Harness& h, sk::RecordRequest r) {
    const bool accepted = h.rec->start(std::move(r)).accepted;
    CHECK(accepted);
    const bool recording = accepted && h.waitState(sk::SessionState::Recording);
    CHECK(recording);
    return recording;
}

// Остановить и получить проверенный файл.
inline std::optional<sk::RecordResult> stopAndWait(Harness& h) {
    CHECK(h.rec->stop().accepted);
    auto result = h.waitResult();
    CHECK(result.has_value());
    if (result) {
        CHECK_EQ(std::string(sk::errorName(result->error.code)), std::string("None"));
        CHECK(std::filesystem::exists(result->file));
    }
    return result;
}

}  // namespace rectest
