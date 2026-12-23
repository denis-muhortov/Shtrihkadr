#include "timeline.h"

#include <algorithm>
#include <cstdio>

namespace sk {

void Timeline::start(Ticks now) {
    if (started()) return;
    spans_.push_back({now, 0, 0, false});
}

void Timeline::pause(Ticks now) {
    if (!running()) return;
    Span& span = spans_.back();
    span.clockEnd = std::max(now, span.clockBegin);
    span.closed = true;
}

void Timeline::resume(Ticks now) {
    if (!started() || running() || stopped_) return;
    const Span& last = spans_.back();
    const Ticks media = last.mediaBegin + (last.clockEnd - last.clockBegin);
    spans_.push_back({std::max(now, last.clockEnd), 0, media, false});
}

void Timeline::stop(Ticks now) {
    if (!started()) return;
    pause(now);
    stopped_ = true;
}

std::optional<Ticks> Timeline::toMedia(Ticks clock) const {
    for (auto it = spans_.rbegin(); it != spans_.rend(); ++it) {
        if (clock < it->clockBegin) continue;
        if (it->closed && clock >= it->clockEnd) return std::nullopt;
        return it->mediaBegin + (clock - it->clockBegin);
    }
    return std::nullopt;
}

Ticks Timeline::duration(Ticks now) const {
    if (!started()) return 0;
    const Span& last = spans_.back();
    const Ticks end = last.closed ? last.clockEnd : std::max(now, last.clockBegin);
    return last.mediaBegin + (end - last.clockBegin);
}

std::optional<FramePacer::Due> FramePacer::poll(Ticks media) {
    if (fps_ <= 0 || media < 0 || media < nextDue()) return std::nullopt;
    // Наибольший k, для которого frameToTicks(k) <= media.
    const std::int64_t frame = ((media + 1) * fps_ - 1) / kTicksPerSecond;
    const Due due{frame, frame - next_};
    next_ = frame + 1;
    ++produced_;
    skipped_ += due.skipped;
    return due;
}

std::string formatDuration(Ticks duration) {
    const long long total = static_cast<long long>(std::max<Ticks>(duration, 0) / kTicksPerSecond);
    const long long hours = total / 3600;
    const int minutes = static_cast<int>(total / 60 % 60), seconds = static_cast<int>(total % 60);
    char text[40] = {};
    if (hours > 0) std::snprintf(text, sizeof text, "%lld:%02d:%02d", hours, minutes, seconds);
    else std::snprintf(text, sizeof text, "%02d:%02d", minutes, seconds);
    return text;
}

}  // namespace sk
