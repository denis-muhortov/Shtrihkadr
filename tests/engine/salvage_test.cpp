// Ничего из записанного не пропадает молча: неполная сборка, хвост звука, фрагмент вне списка,
// занятый перечень сеансов.
#include <fstream>

#include "../../src/engine/encode/media_reader.h"
#include "../../src/engine/platform/shell.h"
#include "../../src/engine/record/recovery.h"
#include "../../src/engine/record/session_store.h"
#include "media_scene.h"

namespace {

using namespace sktest::media;

constexpr sk::Ticks kQuarter = sk::kTicksPerSecond / 4;

// Прерванный сеанс с готовыми фрагментами в <temp>/video и перечнем в <temp>/app.
struct Interrupted {
    explicit Interrupted(const TempFolder& temp) : video(temp.path / "video"), app(temp.path / "app") {
        auto created = sk::record::SessionFolder::create(video, app);
        REQUIRE(created.ok());
        folder = created->path();
        manifest = record(folder, sequence(0, 390));
        REQUIRE(manifest.segments.size() >= 3);
    }  // блокировка снята вместе с created

    std::filesystem::path video, app, folder;
    sk::RecoveryManifest manifest;
};

}  // namespace

TEST(salvage_partial_file_keeps_all_fragments) {
    if (!available()) return;
    const TempFolder temp("salvage-partial");
    const Interrupted session(temp);
    // Второй фрагмент временно недоступен, остальные исправны.
    const auto second = session.folder / session.manifest.segments[1].file;
    const auto aside = temp.path / "aside.mp4";
    std::error_code ec;
    std::filesystem::rename(second, aside, ec);
    REQUIRE(!ec);

    auto list = sk::findUnfinished(session.app);
    REQUIRE(list.size() == 1);
    const auto partial = sk::recoverSession(list[0], session.video);
    CHECK(!partial.error);
    CHECK(partial.partial);
    CHECK(std::filesystem::exists(partial.file));
    CHECK(partial.fragments == session.folder);
    CHECK_EQ(partial.savedFragments, static_cast<int>(session.manifest.segments.size()));
    CHECK_EQ(partial.savedDuration, session.manifest.duration());
    CHECK(std::filesystem::exists(session.folder / session.manifest.segments[2].file));

    // Сеанс остался в списке, и после устранения причины собирается целиком.
    std::filesystem::rename(aside, second, ec);
    REQUIRE(!ec);
    list = sk::findUnfinished(session.app);
    REQUIRE(list.size() == 1);
    const auto whole = sk::recoverSession(list[0], session.video);
    CHECK(!whole.error);
    CHECK(whole.fragments.empty());
    CHECK_EQ(whole.savedFragments, 0);
    CHECK(whole.file != partial.file);
    CHECK_NEAR(whole.duration, 13 * sk::kTicksPerSecond, kQuarter);
    CHECK(!std::filesystem::exists(session.folder));
    CHECK(std::filesystem::exists(partial.file));
    CHECK(sk::findUnfinished(session.app).empty());
}

// В «Выбрать папку» указали саму папку сеанса, глубже неё или соседнюю: их удаляют после сборки, поэтому ролик кладётся рядом с остальными.
TEST(salvage_target_inside_the_session_keeps_the_file) {
    if (!available()) return;
    for (const char* below : {".", "./deeper", "../other"}) {
        const TempFolder temp("salvage-inside");
        const Interrupted session(temp);
        const auto list = sk::findUnfinished(session.app);
        REQUIRE(list.size() == 1);
        const auto target = (session.folder / below).lexically_normal();
        const auto result = sk::recoverSession(list[0], target);
        CHECK(!result.error);
        CHECK(std::filesystem::exists(result.file));
        CHECK(result.file.parent_path() == session.video);
        CHECK(!std::filesystem::exists(session.folder));
    }
}

TEST(salvage_sound_after_last_frame_does_not_break_the_file) {
    if (!available()) return;
    const TempFolder temp("salvage-sound");
    const auto manifest = record(temp.path, sequence(0, 60), 2 * sk::kAudioRate);
    const auto output = temp.path / "full.mp4";
    const auto report = sk::assemble(temp.path, manifest, output);
    REQUIRE(report.ok());
    CHECK_NEAR(report->duration, 2 * sk::kTicksPerSecond, kQuarter);
    CHECK(!sk::verifyMp4(output, report->duration, kFrame));
    const auto info = sk::readMediaInfo(output);
    REQUIRE(info.ok());
    CHECK(info->hasAudio);
    CHECK_NEAR(info->duration, 2 * sk::kTicksPerSecond, kQuarter);
}

TEST(salvage_closed_fragment_missing_from_the_list) {
    if (!available()) return;
    const TempFolder temp("salvage-unlisted");
    const Interrupted session(temp);
    sk::RecoveryManifest shorter = session.manifest;
    shorter.segments.pop_back();
    REQUIRE(!sk::saveManifest(session.folder, shorter));

    sk::RecoveryManifest restored = shorter;
    CHECK_EQ(sk::adoptUnlisted(session.folder, restored), 1);
    CHECK(restored.segments == session.manifest.segments);

    const auto list = sk::findUnfinished(session.app);
    REQUIRE(list.size() == 1);
    const auto result = sk::recoverSession(list[0], session.video);
    CHECK(!result.error);
    CHECK_NEAR(result.duration, 13 * sk::kTicksPerSecond, kQuarter);
}

// Уборку готового сеанса оборвал чужой открытый файл: остаток не забыт и удаляется при следующем чтении перечня.
TEST(salvage_leftover_of_a_finished_session_is_cleaned) {
    const TempFolder temp("salvage-leftover");
    const auto app = temp.path / "app";
    auto created = sk::record::SessionFolder::create(temp.path / "video", app);
    REQUIRE(created.ok());
    const auto folder = created->path();
    std::ofstream(folder / "seg-000001.mp4", std::ios::binary) << "fragment";
    std::ofstream(folder / "seg-000002.mp4", std::ios::binary) << "fragment";
    sk::RecoveryManifest manifest;
    manifest.sessionId = created->id();
    manifest.frame = {640, 360};
    manifest.fps = 30;
    manifest.state = sk::ManifestState::Done;
    REQUIRE(!sk::saveManifest(folder, manifest));
    {
        const sk::UniqueFile busy(::CreateFileW((folder / "seg-000002.mp4").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
        REQUIRE(static_cast<bool>(busy));
        created.value().remove();
        CHECK(!std::filesystem::exists(folder / "seg-000001.mp4"));
        CHECK(std::filesystem::exists(folder / "seg-000002.mp4"));
        CHECK_EQ(sk::record::readSessionIndex(app).size(), std::size_t{1});
        CHECK(sk::findUnfinished(app).empty());  // пользователю готовый ролик заново не предлагается
        CHECK(std::filesystem::exists(folder / "seg-000002.mp4"));
    }
    CHECK(sk::findUnfinished(app).empty());
    CHECK(!std::filesystem::exists(folder));
    CHECK(sk::findUnfinished(app).empty());
    CHECK(sk::record::readSessionIndex(app).empty());
}

TEST(salvage_busy_session_index_is_not_overwritten) {
    const TempFolder temp("salvage-index");
    const auto index = temp.path / "sessions.json";
    REQUIRE(!sk::record::addToSessionIndex(temp.path, temp.path / "one"));
    {
        const sk::UniqueFile busy(::CreateFileW(index.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                                FILE_ATTRIBUTE_NORMAL, nullptr));
        REQUIRE(static_cast<bool>(busy));
        CHECK(static_cast<bool>(sk::record::addToSessionIndex(temp.path, temp.path / "two")));
    }
    CHECK_EQ(sk::record::readSessionIndex(temp.path).size(), std::size_t{1});
    REQUIRE(!sk::record::addToSessionIndex(temp.path, temp.path / "two"));
    CHECK_EQ(sk::record::readSessionIndex(temp.path).size(), std::size_t{2});

    // Повреждённый перечень не теряется: копия остаётся рядом.
    std::ofstream(index, std::ios::binary | std::ios::trunc) << "{broken";
    REQUIRE(!sk::record::addToSessionIndex(temp.path, temp.path / "three"));
    CHECK(std::filesystem::exists(temp.path / "sessions.damaged.json"));
    CHECK_EQ(sk::record::readSessionIndex(temp.path).size(), std::size_t{1});
}
