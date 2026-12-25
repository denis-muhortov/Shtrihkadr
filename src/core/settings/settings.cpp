#include "settings.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>

namespace sk {
namespace {

// Порядок имён совпадает с порядком значений перечисления.
constexpr const char* kThemes[] = {"system", "light", "dark"};
constexpr const char* kFolderModes[] = {"standard", "shared", "separate"};
constexpr const char* kSizes[] = {"fit1080", "source"};
constexpr const char* kQualities[] = {"economy", "standard", "high"};
constexpr const char* kCameraActions[] = {"newRegion", "currentFrame", "monitor", "window", "lastRegion"};
constexpr const char* kEdges[] = {"none", "top", "bottom", "left", "right"};

constexpr int kMaxPanelOffset = 100'000;

template <class E, std::size_t N>
const char* enumName(E value, const char* const (&names)[N]) {
    const auto i = static_cast<std::size_t>(value);
    return i < N ? names[i] : names[0];
}

template <class E, std::size_t N>
void clampEnum(E& value, const char* const (&)[N], E fallback) {
    if (static_cast<std::size_t>(value) >= N) value = fallback;
}

// read оставляет прежнее значение, если поле отсутствует или имеет чужой тип.
template <class E, std::size_t N>
void read(const Json& json, E& value, const char* const (&names)[N]) {
    const std::string text = json.asString();
    for (std::size_t i = 0; i < N; ++i) {
        if (text == names[i]) value = static_cast<E>(i);
    }
}
void read(const Json& json, bool& value) { value = json.asBool(value); }
void read(const Json& json, int& value) {
    const std::int64_t n = json.asInt(value);
    value = static_cast<int>(std::clamp<std::int64_t>(n, std::numeric_limits<int>::min(),
                                                      std::numeric_limits<int>::max()));
}
void read(const Json& json, std::uint32_t& value) {
    const std::int64_t n = json.asInt(value);
    if (n >= 0 && n <= std::int64_t{0xFFFFFFFF}) value = static_cast<std::uint32_t>(n);
}
void read(const Json& json, float& value) {
    const double d = json.asDouble(value);
    if (std::fabs(d) <= static_cast<double>(std::numeric_limits<float>::max())) value = static_cast<float>(d);
}
void read(const Json& json, std::string& value) { value = json.asString(value); }

Json object(std::initializer_list<std::pair<const char*, Json>> fields) {
    Json out = Json::object();
    for (const auto& [key, value] : fields) out.set(key, value);
    return out;
}

void clampGain(float& gain) { gain = std::isnan(gain) ? 1.0f : std::clamp(gain, 0.0f, 2.0f); }

void normalizeShortcuts(std::vector<std::string>& ids) {
    std::vector<std::string> kept;
    for (const std::string& id : ids) {
        const auto& known = knownShortcutHints();
        const bool valid = std::any_of(known.begin(), known.end(), [&id](const ShortcutHint& h) { return h.id == id; });
        if (valid && std::find(kept.begin(), kept.end(), id) == kept.end()) kept.push_back(id);
    }
    ids = std::move(kept);
}

// Голый Esc или буква из отредактированного файла отняли бы клавишу у всех программ.
void normalizeHotkeys(HotkeyMap& map) {
    const HotkeyMap defaults = defaultHotkeys();
    for (std::size_t i = 0; i < kHotkeyCount; ++i) {
        Hotkey& h = map[i];
        if (h.empty()) {
            h.modifiers = 0;
            continue;
        }
        const HotkeyIssue issue = checkHotkey(map, static_cast<HotkeyCommand>(i), h);
        if (issue != HotkeyIssue::NeedsModifier && issue != HotkeyIssue::Reserved) continue;
        h = defaults[i];
        // Исходное сочетание могло достаться другой команде: лучше без назначения, чем спор за клавишу.
        if (checkHotkey(map, static_cast<HotkeyCommand>(i), h) == HotkeyIssue::Duplicate) h = Hotkey{};
    }
}

Json toolsToJson(const std::vector<InkSettings::Tool>& tools) {
    Json list = Json::array();
    for (const auto& tool : tools) list.push(object({{"color", tool.color}, {"width", tool.width}}));
    return list;
}

}  // namespace

void normalize(Settings& s) {
    clampEnum(s.general.theme, kThemes, ThemeChoice::System);
    clampEnum(s.folders.mode, kFolderModes, FolderMode::Standard);
    clampEnum(s.video.size, kSizes, SizeProfile::Fit1080);
    clampEnum(s.video.quality, kQualities, Quality::Standard);
    if (s.video.fps != 60) s.video.fps = 30;
    if (s.video.countdown != 0 && s.video.countdown != 5) s.video.countdown = 3;
    clampGain(s.audio.outputGain);
    clampGain(s.audio.inputGain);
    clampEnum(s.shots.idleAction, kCameraActions, CameraAction::NewRegion);
    s.pointer.haloSize = std::clamp(s.pointer.haloSize, 24, 120);
    s.pointer.haloOpacity = std::clamp(s.pointer.haloOpacity, 10, 90);
    normalizeShortcuts(s.pointer.allowedShortcuts);
    s.ink.tools.resize(kInkToolCount);
    for (auto& tool : s.ink.tools) tool.width = std::clamp(tool.width, 1, 64);
    s.ink.fontSize = std::clamp(s.ink.fontSize, 8, 96);
    clampEnum(s.panel.edge, kEdges, DockEdge::Top);
    clampEnum(s.panel.tab, kEdges, DockEdge::None);
    s.panel.x = std::clamp(s.panel.x, -kMaxPanelOffset, kMaxPanelOffset);
    s.panel.y = std::clamp(s.panel.y, -kMaxPanelOffset, kMaxPanelOffset);
    normalizeHotkeys(s.hotkeys);
    if (s.reducedMotion != 0 && s.reducedMotion != 1) s.reducedMotion = -1;
}

Json settingsToJson(const Settings& s) {
    Json shortcuts = Json::array();
    for (const std::string& id : s.pointer.allowedShortcuts) shortcuts.push(id);
    Json hotkeys = Json::object();
    for (std::size_t i = 0; i < kHotkeyCount; ++i) {
        hotkeys.set(hotkeyId(static_cast<HotkeyCommand>(i)), serializeHotkey(s.hotkeys[i]));
    }
    const auto& g = s.general;
    const auto& f = s.folders;
    const auto& v = s.video;
    const auto& a = s.audio;
    const auto& p = s.pointer;
    return object({
        {"version", Settings::kVersion},
        {"general", object({{"showPanelAtLogin", g.showPanelAtLogin}, {"alwaysOnTop", g.alwaysOnTop},
                            {"rememberPosition", g.rememberPosition}, {"theme", enumName(g.theme, kThemes)},
                            {"firstRunDone", g.firstRunDone}, {"sourceFrame", g.sourceFrame},
                            {"autostartAsked", g.autostartAsked}})},
        {"folders", object({{"mode", enumName(f.mode, kFolderModes)}, {"shared", f.shared}, {"videos", f.videos},
                            {"shots", f.shots}, {"videosConfirmed", f.videosConfirmed},
                            {"shotsConfirmed", f.shotsConfirmed}})},
        {"video", object({{"size", enumName(v.size, kSizes)}, {"fps", v.fps},
                          {"quality", enumName(v.quality, kQualities)}, {"countdown", v.countdown},
                          {"checkBeforeStart", v.checkBeforeStart}})},
        {"audio", object({{"speaker", a.speaker}, {"microphone", a.microphone},
                          {"rememberMicrophone", a.rememberMicrophone}, {"outputDevice", a.outputDevice},
                          {"inputDevice", a.inputDevice}, {"outputGain", static_cast<double>(a.outputGain)},
                          {"inputGain", static_cast<double>(a.inputGain)},
                          {"windowAudioNoticeShown", a.windowAudioNoticeShown}})},
        {"shots", object({{"idleAction", enumName(s.shots.idleAction, kCameraActions)},
                          {"copyToClipboard", s.shots.copyToClipboard},
                          {"reviewBeforeSave", s.shots.reviewBeforeSave},
                          {"includePointer", s.shots.includePointer}})},
        {"pointer", object({{"showCursor", p.showCursor}, {"halo", p.halo}, {"haloSize", p.haloSize},
                            {"haloColor", p.haloColor}, {"haloOpacity", p.haloOpacity}, {"clicks", p.clicks},
                            {"shortcuts", p.shortcuts}, {"allowedShortcuts", shortcuts}})},
        {"ink", object({{"tools", toolsToJson(s.ink.tools)}, {"fillShapes", s.ink.fillShapes},
                        {"fontSize", s.ink.fontSize}})},
        {"panel", object({{"known", s.panel.known}, {"monitor", s.panel.monitor}, {"x", s.panel.x},
                          {"y", s.panel.y}, {"edge", enumName(s.panel.edge, kEdges)},
                          {"compact", s.panel.compact}, {"tab", enumName(s.panel.tab, kEdges)}})},
        {"hotkeys", hotkeys},
        {"historyEnabled", s.historyEnabled},
        {"reducedMotion", s.reducedMotion},
    });
}

Settings settingsFromJson(const Json& json) {
    Settings s;
    const Json& g = json["general"];
    read(g["showPanelAtLogin"], s.general.showPanelAtLogin);
    read(g["alwaysOnTop"], s.general.alwaysOnTop);
    read(g["rememberPosition"], s.general.rememberPosition);
    read(g["theme"], s.general.theme, kThemes);
    read(g["firstRunDone"], s.general.firstRunDone);
    read(g["sourceFrame"], s.general.sourceFrame);
    read(g["autostartAsked"], s.general.autostartAsked);

    const Json& f = json["folders"];
    read(f["mode"], s.folders.mode, kFolderModes);
    read(f["shared"], s.folders.shared);
    read(f["videos"], s.folders.videos);
    read(f["shots"], s.folders.shots);
    read(f["cloudNoticeShown"], s.folders.videosConfirmed);  // прежний общий признак
    read(f["cloudNoticeShown"], s.folders.shotsConfirmed);
    read(f["videosConfirmed"], s.folders.videosConfirmed);
    read(f["shotsConfirmed"], s.folders.shotsConfirmed);

    const Json& v = json["video"];
    read(v["size"], s.video.size, kSizes);
    read(v["fps"], s.video.fps);
    read(v["quality"], s.video.quality, kQualities);
    read(v["countdown"], s.video.countdown);
    read(v["checkBeforeStart"], s.video.checkBeforeStart);

    const Json& a = json["audio"];
    read(a["speaker"], s.audio.speaker);
    read(a["microphone"], s.audio.microphone);
    read(a["rememberMicrophone"], s.audio.rememberMicrophone);
    read(a["outputDevice"], s.audio.outputDevice);
    read(a["inputDevice"], s.audio.inputDevice);
    read(a["outputGain"], s.audio.outputGain);
    read(a["inputGain"], s.audio.inputGain);
    read(a["windowAudioNoticeShown"], s.audio.windowAudioNoticeShown);

    const Json& shots = json["shots"];
    read(shots["idleAction"], s.shots.idleAction, kCameraActions);
    read(shots["copyToClipboard"], s.shots.copyToClipboard);
    read(shots["reviewBeforeSave"], s.shots.reviewBeforeSave);
    read(shots["includePointer"], s.shots.includePointer);

    const Json& p = json["pointer"];
    read(p["showCursor"], s.pointer.showCursor);
    read(p["halo"], s.pointer.halo);
    read(p["haloSize"], s.pointer.haloSize);
    read(p["haloColor"], s.pointer.haloColor);
    read(p["haloOpacity"], s.pointer.haloOpacity);
    read(p["clicks"], s.pointer.clicks);
    read(p["shortcuts"], s.pointer.shortcuts);
    for (const Json& id : p["allowedShortcuts"].asArray()) s.pointer.allowedShortcuts.push_back(id.asString());

    const Json& ink = json["ink"];
    // Лишние элементы не читаем: normalize всё равно отбросит их.
    for (const Json& item : ink["tools"].asArray()) {
        if (s.ink.tools.size() == kInkToolCount) break;
        InkSettings::Tool tool;
        read(item["color"], tool.color);
        read(item["width"], tool.width);
        s.ink.tools.push_back(tool);
    }
    read(ink["fillShapes"], s.ink.fillShapes);
    read(ink["fontSize"], s.ink.fontSize);

    const Json& panel = json["panel"];
    read(panel["known"], s.panel.known);
    read(panel["monitor"], s.panel.monitor);
    read(panel["x"], s.panel.x);
    read(panel["y"], s.panel.y);
    read(panel["edge"], s.panel.edge, kEdges);
    read(panel["compact"], s.panel.compact);
    read(panel["tab"], s.panel.tab, kEdges);

    for (std::size_t i = 0; i < kHotkeyCount; ++i) {
        const Json& text = json["hotkeys"][hotkeyId(static_cast<HotkeyCommand>(i))];
        if (!text.isString()) continue;
        if (const auto hotkey = parseHotkey(text.asString())) s.hotkeys[i] = *hotkey;
    }
    read(json["historyEnabled"], s.historyEnabled);
    read(json["reducedMotion"], s.reducedMotion);
    normalize(s);
    return s;
}

}  // namespace sk
