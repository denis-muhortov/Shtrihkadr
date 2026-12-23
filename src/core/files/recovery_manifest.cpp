#include "recovery_manifest.h"

#include <utility>

#include "../base/text.h"
#include "naming.h"

namespace sk {
namespace {

// Заведомо выше реальных значений и не даёт переполнения: кадры потом переводятся в Ticks.
constexpr std::int64_t kMaxFrames = 10'000'000'000;
constexpr std::int64_t kMaxCount = 1'000'000'000'000'000;
constexpr std::int64_t kMaxSide = 32'768;
constexpr std::int64_t kMaxFps = 240;

constexpr std::pair<ManifestState, const char*> kStates[] = {
    {ManifestState::Recording, "recording"},
    {ManifestState::Assembling, "assembling"},
    {ManifestState::Failed, "failed"},
    {ManifestState::Done, "done"},
};

const char* stateName(ManifestState state) {
    for (const auto& [value, name] : kStates) {
        if (value == state) return name;
    }
    return "failed";
}

// Имя должно оставаться внутри папки сеанса: без разделителей, дисков, потоков NTFS и «..».
bool safeName(const std::string& name) {
    return name.find("..") == std::string::npos && validateFileStem(toWide(name)).empty();
}

template <class T>
bool readNumber(const Json& json, std::int64_t low, std::int64_t high, T& out) {
    if (!json.isNumber()) return false;
    const std::int64_t value = json.asInt(low - 1);
    if (value < low || value > high) return false;
    out = static_cast<T>(value);
    return true;
}

bool readSegment(const Json& json, SegmentInfo& s) {
    if (!json["file"].isString()) return false;
    s.file = json["file"].asString();
    return safeName(s.file) && readNumber(json["index"], 0, 1'000'000'000, s.index) &&
           readNumber(json["firstFrame"], 0, kMaxFrames, s.firstFrame) &&
           readNumber(json["frameCount"], 0, kMaxFrames, s.frameCount) &&
           readNumber(json["firstAudioUnit"], 0, kMaxCount, s.firstAudioUnit) &&
           readNumber(json["audioUnitCount"], 0, kMaxCount, s.audioUnitCount) &&
           readNumber(json["bytes"], 0, kMaxCount, s.bytes);
}

bool follows(const SegmentInfo& next, const SegmentInfo& previous) {
    return next.index > previous.index && next.firstFrame >= previous.firstFrame + previous.frameCount &&
           next.firstAudioUnit >= previous.firstAudioUnit + previous.audioUnitCount;
}

}  // namespace

std::int64_t RecoveryManifest::totalFrames() const {
    std::int64_t total = 0;
    for (const SegmentInfo& s : segments) total += s.frameCount;
    return total;
}

// По шкале, а не по числу кадров: пропущенные на слабом компьютере кадры ролик не укорачивают.
Ticks RecoveryManifest::duration() const {
    if (fps <= 0 || segments.empty()) return 0;
    const SegmentInfo& last = segments.back();
    return frameToTicks(last.firstFrame + last.frameCount - segments.front().firstFrame, fps);
}

Json RecoveryManifest::toJson() const {
    Json list = Json::array();
    for (const SegmentInfo& s : segments) {
        Json item = Json::object();
        item.set("index", s.index).set("file", s.file).set("firstFrame", s.firstFrame);
        item.set("frameCount", s.frameCount).set("firstAudioUnit", s.firstAudioUnit);
        item.set("audioUnitCount", s.audioUnitCount).set("bytes", s.bytes);
        list.push(std::move(item));
    }
    Json size = Json::object();
    size.set("w", frame.w).set("h", frame.h);
    Json json = Json::object();
    json.set("version", kVersion).set("sessionId", sessionId).set("outputName", outputName);
    json.set("frame", std::move(size)).set("fps", fps).set("hasAudio", hasAudio);
    json.set("state", stateName(state)).set("segments", std::move(list));
    return json;
}

std::optional<RecoveryManifest> RecoveryManifest::fromJson(const Json& json) {
    RecoveryManifest m;
    int version = 0;
    if (!readNumber(json["version"], kVersion, kVersion, version)) return std::nullopt;
    if (!json["sessionId"].isString() || !json["outputName"].isString() || !json["segments"].isArray()) {
        return std::nullopt;
    }
    m.sessionId = json["sessionId"].asString();
    m.outputName = json["outputName"].asString();
    if (!m.outputName.empty() && !safeName(m.outputName)) return std::nullopt;
    if (!readNumber(json["frame"]["w"], 1, kMaxSide, m.frame.w) ||
        !readNumber(json["frame"]["h"], 1, kMaxSide, m.frame.h) || !readNumber(json["fps"], 1, kMaxFps, m.fps)) {
        return std::nullopt;
    }
    // Оба запасных значения совпадают только для настоящего bool.
    m.hasAudio = json["hasAudio"].asBool(false);
    if (m.hasAudio != json["hasAudio"].asBool(true)) return std::nullopt;
    const std::string state = json["state"].asString();
    bool known = false;
    for (const auto& [value, name] : kStates) {
        if (state == name) {
            m.state = value;
            known = true;
        }
    }
    if (!known) return std::nullopt;
    for (const Json& item : json["segments"].asArray()) {
        SegmentInfo s;
        if (!readSegment(item, s)) return std::nullopt;
        if (!m.segments.empty() && !follows(s, m.segments.back())) return std::nullopt;
        m.segments.push_back(std::move(s));
    }
    return m;
}

}  // namespace sk
