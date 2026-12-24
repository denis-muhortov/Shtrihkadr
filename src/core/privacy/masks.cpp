#include "masks.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace sk {
namespace {

RectI sourceBounds(SizeI source) { return {0, 0, source.w, source.h}; }

// Прямоугольник с запасом плашки, обрезанный clip. Считается в 64 битах без переполнения.
RectI withMargin(const RectI& rect, const RectI& clip) {
    if (rect.empty() || clip.empty()) return {};
    const std::int64_t l = std::max<std::int64_t>(std::int64_t{rect.x} - kPlateMargin, clip.x);
    const std::int64_t t = std::max<std::int64_t>(std::int64_t{rect.y} - kPlateMargin, clip.y);
    const std::int64_t r = std::min(std::int64_t{rect.x} + rect.w + kPlateMargin, std::int64_t{clip.x} + clip.w);
    const std::int64_t b = std::min(std::int64_t{rect.y} + rect.h + kPlateMargin, std::int64_t{clip.y} + clip.h);
    if (r <= l || b <= t) return {};
    return {static_cast<int>(l), static_cast<int>(t), static_cast<int>(r - l), static_cast<int>(b - t)};
}

}  // namespace

bool framePermitted(const MaskSet& set, const GeometryKey& frame) {
    return !set.active() || set.verified == frame;
}

RectI newMaskRect(const RectI& visible, std::size_t count) {
    if (visible.empty()) return {};
    const int w = std::clamp(visible.w / 4, 1, visible.w);
    const int h = std::clamp(visible.h / 10, std::min(24, visible.h), visible.h);
    const int shift = static_cast<int>(count % 5) * (h + 8);
    return {visible.x + (visible.w - w) / 2, std::min(visible.y + visible.h / 4 + shift, visible.y + visible.h - h),
            w, h};
}

std::uint32_t stepMask(const std::vector<Mask>& masks, std::uint32_t selected, int direction) {
    if (masks.empty()) return 0;
    const std::size_t n = masks.size();
    const auto it = std::find_if(masks.begin(), masks.end(), [selected](const Mask& m) { return m.id == selected; });
    if (it == masks.end()) return direction < 0 ? masks.back().id : masks.front().id;
    const std::size_t at = static_cast<std::size_t>(it - masks.begin());
    return masks[(at + (direction < 0 ? n - 1 : 1)) % n].id;
}

RectI plateRect(const Mask& mask, SizeI source) { return withMargin(mask.rect, sourceBounds(source)); }

RectI plateInOutput(const Mask& mask, SizeI source, const RectI& content) {
    const RectI plate = plateRect(mask, source);
    if (plate.empty() || content.empty()) return {};
    const auto down = [](std::int64_t v, int to, int from) { return v * to / from; };
    const auto up = [](std::int64_t v, int to, int from) { return (v * to + from - 1) / from; };
    // Округление только наружу: лишний закрытый пиксель безопасен, открытый — нет.
    const std::int64_t l = down(plate.x, content.w, source.w);
    const std::int64_t t = down(plate.y, content.h, source.h);
    const std::int64_t r = std::min<std::int64_t>(up(plate.right(), content.w, source.w), content.w);
    const std::int64_t b = std::min<std::int64_t>(up(plate.bottom(), content.h, source.h), content.h);
    return {content.x + static_cast<int>(l), content.y + static_cast<int>(t), static_cast<int>(r - l),
            static_cast<int>(b - t)};
}

MaskEditor::MaskEditor(MaskSet current, GeometryKey geometry)
    : current_(std::move(current)), geometry_(geometry), draft_(current_.masks) {
    for (const Mask& m : draft_) nextId_ = std::max(nextId_, m.id + 1);
}

std::uint32_t MaskEditor::add(MaskKind kind, RectI rect) {
    const RectI clipped = intersect(rect, sourceBounds(geometry_.size));
    if (clipped.empty()) return 0;
    draft_.push_back({nextId_, kind, clipped});
    return nextId_++;
}

bool MaskEditor::update(std::uint32_t id, RectI rect) {
    const RectI clipped = intersect(rect, sourceBounds(geometry_.size));
    if (clipped.empty()) return false;
    for (Mask& m : draft_) {
        if (m.id != id) continue;
        m.rect = clipped;
        return true;
    }
    return false;
}

bool MaskEditor::setKind(std::uint32_t id, MaskKind kind) {
    for (Mask& m : draft_) {
        if (m.id != id) continue;
        m.kind = kind;
        return true;
    }
    return false;
}

bool MaskEditor::remove(std::uint32_t id) {
    return std::erase_if(draft_, [id](const Mask& m) { return m.id == id; }) != 0;
}

void MaskEditor::removeAll() { draft_.clear(); }

std::optional<std::uint32_t> MaskEditor::hitTest(PointI p) const {
    for (auto it = draft_.rbegin(); it != draft_.rend(); ++it) {
        if (it->rect.contains(p)) return it->id;
    }
    return std::nullopt;
}

bool MaskEditor::changed() const { return draft_ != current_.masks; }

MaskSet MaskEditor::apply() {
    current_.masks = draft_;
    current_.verified = geometry_;
    ++current_.revision;
    return current_;
}

ShotDecision decideShot(const MaskSet& videoMasks, const VideoOrigin& video, const ShotOrigin& shot) {
    if (!videoMasks.active() || shot.kind == ShotOrigin::Kind::CurrentFrame) return {};
    const ShotDecision fromScratch{ShotRule::ReviewFromScratch, {}};

    const bool videoOnMonitor = video.kind == VideoOrigin::Kind::Monitor || video.kind == VideoOrigin::Kind::Region;
    const bool shotOnMonitor = shot.kind == ShotOrigin::Kind::Monitor || shot.kind == ShotOrigin::Kind::Region;
    if (!videoOnMonitor || !shotOnMonitor || video.monitor == 0 || video.monitor != shot.monitor) return fromScratch;
    // Источник изменил размер после проверки масок: их координаты больше ничего не гарантируют.
    const SizeI verified = videoMasks.verified.size;
    if (!verified.empty() && verified != video.onMonitor.size()) return fromScratch;
    if (!video.current.size.empty() && video.current != videoMasks.verified) return fromScratch;

    ShotDecision decision{ShotRule::ReviewWithMasks, {}};
    const RectI shotLocal{0, 0, shot.onMonitor.w, shot.onMonitor.h};
    for (const Mask& mask : videoMasks.masks) {
        const RectI local = mask.rect.offset(video.onMonitor.x - shot.onMonitor.x, video.onMonitor.y - shot.onMonitor.y);
        RectI visible = intersect(local, shotLocal);
        // Сама маска мимо снимка, но её запас заходит внутрь: эту полоску тоже нужно закрыть.
        if (visible.empty()) visible = withMargin(local, shotLocal);
        if (!visible.empty()) decision.masks.push_back({mask.id, mask.kind, visible});
    }
    return decision;
}

void enforcePlates(std::uint8_t* bgra, int stride, SizeI frame, const std::vector<RectI>& plates) {
    if (!bgra || frame.empty()) return;
    static constexpr std::uint8_t kPixel[4] = {
        static_cast<std::uint8_t>(kPlateColor & 0xFF), static_cast<std::uint8_t>((kPlateColor >> 8) & 0xFF),
        static_cast<std::uint8_t>((kPlateColor >> 16) & 0xFF), static_cast<std::uint8_t>(kPlateColor >> 24)};
    for (const RectI& plate : plates) {
        const RectI r = intersect(plate, {0, 0, frame.w, frame.h});
        if (r.empty()) continue;
        const std::size_t bytes = static_cast<std::size_t>(r.w) * 4;
        std::uint8_t* first = bgra + static_cast<std::ptrdiff_t>(r.y) * stride + static_cast<std::ptrdiff_t>(r.x) * 4;
        for (int x = 0; x < r.w; ++x) std::memcpy(first + static_cast<std::ptrdiff_t>(x) * 4, kPixel, 4);
        for (int y = 1; y < r.h; ++y) std::memcpy(first + static_cast<std::ptrdiff_t>(y) * stride, first, bytes);
    }
}

}  // namespace sk
