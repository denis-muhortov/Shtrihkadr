// Отказы сохранения: фрагменты остаются, ложного успеха нет, повторная сборка проходит.
#include <atomic>
#include <fstream>

#include "../../src/core/base/text.h"
#include "../../src/core/files/save_paths.h"
#include "../../src/engine/encode/media_reader.h"
#include "../../src/engine/record/recorder_hooks.h"
#include "../../src/engine/record/recovery.h"
#include "record_harness.h"

using namespace sk;
using namespace rectest;

namespace {

// Подмены не должны переживать тест даже при досрочном выходе.
struct HooksGuard {
    ~HooksGuard() { recorderHooks() = {}; }
};

}  // namespace

TEST(recovery_low_disk_keeps_fragments_then_recovers) {
    const Dirs dirs("rcv-disk");
    TestWindow window(80, 80, 480, 360);
    const HooksGuard guard;
    static std::atomic<bool> full{false};
    full = false;
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r)) return;
    recorderHooks().freeSpace = [](const std::filesystem::path&) -> std::optional<std::uint64_t> {
        return full ? 0 : std::uint64_t{1} << 40;
    };
    if (!startRecording(h, r)) return;
    pause(1200ms);
    full = true;
    const auto failed = h.waitResult();
    REQUIRE(failed.has_value());
    CHECK(failed->reason == StopReason::DiskLow);
    CHECK(failed->error.code == ErrorCode::DiskFull);
    CHECK(failed->file.empty());
    REQUIRE(!failed->fragments.empty());
    CHECK(std::filesystem::exists(failed->fragments / RecoveryManifest::kFileName));
    CHECK(countFiles(failed->fragments, ".mp4") > 0);
    CHECK_EQ(failed->savedFragments, static_cast<int>(countFiles(failed->fragments, ".mp4")));
    CHECK(seconds(failed->savedDuration) > 0.5);
    CHECK_EQ(countFiles(dirs.video, ".mp4"), countFiles(failed->fragments, ".mp4"));

    h.rec->waitFinished();
    recorderHooks() = {};
    const auto list = findUnfinished(dirs.app);
    REQUIRE(list.size() == 1);
    CHECK(list[0].bytes > 0);
    const RecordResult recovered = recoverSession(list[0], dirs.video);
    CHECK_EQ(std::string(errorName(recovered.error.code)), std::string("None"));
    REQUIRE(std::filesystem::exists(recovered.file));
    CHECK(seconds(recovered.duration) > 0.5);
    CHECK(!std::filesystem::exists(list[0].folder));
    CHECK_EQ(recovered.savedFragments, 0);
    CHECK_EQ(recovered.savedDuration, Ticks{0});
    CHECK(findUnfinished(dirs.app).empty());
}

TEST(recovery_assembly_failure_keeps_fragments_and_existing_files) {
    const Dirs dirs("rcv-assemble");
    TestWindow window(80, 80, 480, 360);
    const HooksGuard guard;
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r)) return;
    recorderHooks().beforeAssemble = [] { return Error{ErrorCode::MuxFailed, 0}; };
    if (!startRecording(h, r)) return;
    pause(1000ms);
    CHECK(h.rec->stop().accepted);
    const auto failed = h.waitResult();
    REQUIRE(failed.has_value());
    CHECK(failed->error.code == ErrorCode::MuxFailed);
    CHECK(failed->file.empty());
    REQUIRE(!failed->fragments.empty());
    CHECK(failed->savedFragments > 0);
    CHECK(seconds(failed->savedDuration) > 0.5);
    h.rec->waitFinished();

    recorderHooks() = {};
    const auto list = findUnfinished(dirs.app);
    REQUIRE(list.size() == 1);
    CHECK(list[0].manifest.state == ManifestState::Failed);
    // Файл с тем же именем уже лежит в папке назначения.
    const auto occupied = dirs.video / pathFromUtf8(list[0].manifest.outputName);
    {
        std::ofstream out(occupied, std::ios::binary);
        out << "keep";
    }
    float last = 0;
    const RecordResult recovered = recoverSession(list[0], dirs.video, [&](float value) { last = value; });
    CHECK_EQ(std::string(errorName(recovered.error.code)), std::string("None"));
    REQUIRE(std::filesystem::exists(recovered.file));
    CHECK(recovered.file != occupied);
    CHECK_EQ(std::filesystem::file_size(occupied), std::uintmax_t{4});
    CHECK(last > 0.0f);
    const auto info = readMediaInfo(recovered.file);
    REQUIRE(info.ok());
    CHECK(info->hasVideo && info->hasAudio);
}

TEST(recovery_active_session_is_locked) {
    const Dirs dirs("rcv-lock");
    TestWindow window(80, 80, 480, 360);
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r) || !startRecording(h, r)) return;
    pause(500ms);
    CHECK(findUnfinished(dirs.app).empty());

    UnfinishedSession active;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(dirs.video / kRecoveryFolder, ec)) {
        active.folder = entry.path();
    }
    REQUIRE(!active.folder.empty());
    const RecordResult refused = recoverSession(active, dirs.video);
    CHECK(refused.error.code == ErrorCode::Busy);
    CHECK(refused.file.empty());

    const auto result = stopAndWait(h);
    CHECK(result.has_value());
    CHECK(!std::filesystem::exists(active.folder));
    CHECK(findUnfinished(dirs.app).empty());
}
