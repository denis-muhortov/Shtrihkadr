#include <string>

#include "../../src/core/files/recovery_manifest.h"
#include "../check.h"

using namespace sk;

static RecoveryManifest sample() {
    RecoveryManifest m;
    m.sessionId = "20261223-140807";
    m.outputName = "Запись_2026-12-23_14-08-07.mp4";
    m.frame = {1920, 1080};
    m.fps = 60;
    m.hasAudio = false;
    m.state = ManifestState::Failed;
    m.segments = {{0, "seg_000.mp4", 0, 300, 0, 235, 5'000'000}, {1, "seg_001.mp4", 300, 120, 235, 94, 2'000'000}};
    return m;
}

static bool loads(const RecoveryManifest& m) { return RecoveryManifest::fromJson(m.toJson()).has_value(); }

TEST(manifest_round_trip_and_totals) {
    const RecoveryManifest m = sample();
    const auto parsed = Json::parse(m.toJson().dump());
    REQUIRE(parsed.has_value());
    const auto back = RecoveryManifest::fromJson(*parsed);
    REQUIRE(back.has_value());
    CHECK(*back == m);
    CHECK_EQ(m.totalFrames(), 420);
    CHECK_EQ(m.duration(), 7 * kTicksPerSecond);
    RecoveryManifest gap = sample();  // часть кадров пропущена, время между ними осталось
    gap.segments.back().firstFrame += 120;
    CHECK_EQ(gap.totalFrames(), 420);
    CHECK_EQ(gap.duration(), 9 * kTicksPerSecond);
    RecoveryManifest empty = sample();
    empty.segments.clear();
    CHECK(loads(empty));
    CHECK_EQ(empty.totalFrames(), 0);
    CHECK_EQ(empty.duration(), 0);
    for (const auto state : {ManifestState::Recording, ManifestState::Assembling, ManifestState::Done}) {
        empty.state = state;
        const auto again = RecoveryManifest::fromJson(empty.toJson());
        REQUIRE(again.has_value());
        CHECK(again->state == state);
    }
}

TEST(manifest_rejects_paths_in_names) {
    for (const char* name : {"../x.mp4", "..\\x.mp4", "a/b.mp4", "a\\b.mp4", "C:x.mp4", "C:\\x.mp4", "/etc/passwd",
                             "\\\\host\\share", "..", ".", "seg..mp4", "file.mp4:stream", "NUL", "a.mp4 "}) {
        RecoveryManifest segment = sample();
        segment.segments[0].file = name;
        CHECK(!loads(segment));
        RecoveryManifest output = sample();
        output.outputName = name;
        CHECK(!loads(output));
    }
    RecoveryManifest unnamed = sample();
    unnamed.segments[0].file.clear();
    CHECK(!loads(unnamed));
    RecoveryManifest nul = sample();
    nul.segments[0].file = std::string("a\0.mp4", 6);
    CHECK(!loads(nul));
}

TEST(manifest_rejects_broken_order) {
    RecoveryManifest swapped = sample();
    std::swap(swapped.segments[0], swapped.segments[1]);
    CHECK(!loads(swapped));
    RecoveryManifest sameIndex = sample();
    sameIndex.segments[1].index = 0;
    CHECK(!loads(sameIndex));
    RecoveryManifest overlapVideo = sample();
    overlapVideo.segments[1].firstFrame = 299;
    CHECK(!loads(overlapVideo));
    RecoveryManifest overlapAudio = sample();
    overlapAudio.segments[1].firstAudioUnit = 234;
    CHECK(!loads(overlapAudio));
    RecoveryManifest negative = sample();
    negative.segments[0].frameCount = -1;
    CHECK(!loads(negative));
    RecoveryManifest absurd = sample();
    absurd.segments[1].frameCount = 1'000'000'000'000'000;  // переполнило бы длительность
    CHECK(!loads(absurd));
}

TEST(manifest_rejects_damage_and_foreign_version) {
    CHECK(!RecoveryManifest::fromJson(Json()).has_value());
    CHECK(!RecoveryManifest::fromJson(Json::object()).has_value());
    CHECK(!RecoveryManifest::fromJson(Json::array()).has_value());
    for (const char* key : {"version", "frame", "fps", "state", "segments", "outputName", "sessionId", "hasAudio"}) {
        Json json = sample().toJson();
        json.set(key, "мусор/");
        if (std::string(key) == "sessionId") json.set(key, 5);
        CHECK(!RecoveryManifest::fromJson(json).has_value());
    }
    Json future = sample().toJson();
    future.set("version", RecoveryManifest::kVersion + 1);
    CHECK(!RecoveryManifest::fromJson(future).has_value());
    Json broken = sample().toJson();
    broken.set("segments", Json(Json::Array{Json(1)}));
    CHECK(!RecoveryManifest::fromJson(broken).has_value());
    RecoveryManifest noFrame = sample();
    noFrame.frame = {};
    CHECK(!loads(noFrame));
    RecoveryManifest noFps = sample();
    noFps.fps = 0;
    CHECK(!loads(noFps));
}
