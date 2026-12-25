#include "audio_lane.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace sk {
namespace {

constexpr std::int64_t kNoLimit = std::numeric_limits<std::int64_t>::max();
constexpr double kSmoothing = 0.05;    // доля нового измерения: дрожание меток не должно дёргать звук
constexpr double kDeadband = 48;       // 1 мс: меньшее расхождение не исправляется
constexpr double kHurry = 480;         // дальше 10 мс подгонка идёт по два сэмпла на блок
constexpr std::size_t kMeterChunk = 480;
constexpr std::size_t kMeterWindow = 2400;  // ~50 мс
constexpr float kLimiterKnee = 0.8f;
constexpr Ticks kLevelHold = 300 * kTicksPerMs;
constexpr Ticks kReceivingHold = 500 * kTicksPerMs;

// Перевод с округлением к ближайшему: метки получены из номеров сэмплов с отбрасыванием дроби,
// и обратное отбрасывание сдвигало бы границы пауз на сэмпл.
std::int64_t nearestSample(Ticks t) { return ticksToSamples(t + kTicksPerSecond / (2 * kAudioRate)); }

std::size_t ringIndex(std::int64_t sample) {
    return static_cast<std::size_t>(sample % AudioLane::kCapacitySamples) * 2;
}

// Первый сэмпл блока, снятый не раньше boundary.
std::size_t firstSampleAt(Ticks boundary, Ticks blockTime) {
    const Ticks d = boundary - blockTime;
    if (d <= 0) return 0;
    const std::int64_t whole = d / kTicksPerSecond, rest = d % kTicksPerSecond;
    return static_cast<std::size_t>(whole * kAudioRate + (rest * kAudioRate + kTicksPerSecond - 1) / kTicksPerSecond);
}

}  // namespace

void AudioLane::setTimeline(const Timeline& timeline) {
    const std::lock_guard lock(mutex_);
    const bool newRecording = timeline_.started() &&
                              (!timeline.started() || timeline.spans()[0].clockBegin != timeline_.spans()[0].clockBegin);
    if (newRecording) {
        reset();
    } else if (timeline_.running()) {
        // О паузе узнали позже, чем положили снятый уже во время неё звук.
        const std::size_t open = timeline_.spans().size() - 1;
        if (open < timeline.spans().size() && timeline.spans()[open].closed) {
            const Timeline::Span& span = timeline.spans()[open];
            cut(nearestSample(span.mediaBegin + (span.clockEnd - span.clockBegin)));
        }
    }
    timeline_ = timeline;
}

void AudioLane::setEnabled(bool enabled, Ticks at) {
    const std::lock_guard lock(mutex_);
    // Новая команда отменяет всё, что было назначено на тот же момент и позже.
    while (!gates_.empty() && gates_.back().at >= at) gates_.pop_back();
    const bool previous = !gates_.empty() && gates_.back().on;
    if (previous != enabled) gates_.push_back({at, enabled});
    if (enabled) return;
    level_ = {};
    meter_.clear();
    if (timeline_.started()) cut(mediaSampleOf(at));
}

void AudioLane::setGain(float gain) {
    const std::lock_guard lock(mutex_);
    if (std::isfinite(gain)) gain_ = std::clamp(gain, 0.0f, 2.0f);
}

bool AudioLane::enabledAt(Ticks t) const {
    for (auto it = gates_.rbegin(); it != gates_.rend(); ++it) {
        if (it->at <= t) return it->on;
    }
    return false;  // канал молчит, пока его явно не включили
}

std::int64_t AudioLane::mediaSampleOf(Ticks clock) const {
    Ticks media = 0;
    for (const Timeline::Span& span : timeline_.spans()) {
        if (clock < span.clockBegin) break;
        const Ticks end = span.closed ? std::min(clock, span.clockEnd) : clock;
        media = span.mediaBegin + (end - span.clockBegin);
    }
    return nearestSample(media);
}

void AudioLane::push(const float* stereo, std::size_t frames, Ticks captureTime) {
    if (!stereo || frames == 0) return;
    const std::lock_guard lock(mutex_);
    const Ticks end = captureTime + samplesToTicks(static_cast<std::int64_t>(frames));
    if (captureTime - heardUntil_ > kLevelHold) meter_.clear();  // звук до перерыва к новому уровню не относится
    heardUntil_ = std::max(heardUntil_, end);
    if (first_ == 0) first_ = captureTime;

    // Блок делится по всем моментам, где меняется его судьба.
    std::vector<Ticks> edges;
    const auto addEdge = [&](Ticks t) {
        if (t > captureTime && t < end) edges.push_back(t);
    };
    for (const Gate& gate : gates_) addEdge(gate.at);
    for (const Timeline::Span& span : timeline_.spans()) {
        addEdge(span.clockBegin);
        if (span.closed) addEdge(span.clockEnd);
    }
    std::sort(edges.begin(), edges.end());
    edges.push_back(end);

    std::size_t from = 0;
    for (const Ticks edge : edges) {
        const std::size_t to = std::min(firstSampleAt(edge, captureTime), frames);
        if (to <= from) continue;
        const Ticks time = captureTime + samplesToTicks(static_cast<std::int64_t>(from));
        const float* data = stereo + from * 2;
        const std::size_t count = to - from;
        from = to;
        if (!enabledAt(time)) continue;
        meter(data, count);  // индикатор работает и на паузе, и до старта записи
        const std::optional<Ticks> media = timeline_.toMedia(time);
        if (!media) continue;

        Segment segment;
        segment.media = nearestSample(*media);
        segment.limit = kNoLimit;
        const auto& spans = timeline_.spans();
        for (std::size_t i = spans.size(); i-- > 0;) {
            if (time < spans[i].clockBegin) continue;
            segment.span = i;
            if (spans[i].closed) {
                segment.limit = nearestSample(spans[i].mediaBegin + (spans[i].clockEnd - spans[i].clockBegin));
            }
            break;
        }
        for (std::size_t i = 0; i < gates_.size(); ++i) {
            if (gates_[i].at <= time) segment.gate = i + 1;
            else if (!gates_[i].on) segment.limit = std::min(segment.limit, mediaSampleOf(gates_[i].at));
        }
        append(segment, data, count);
    }
}

std::int64_t AudioLane::openedAt(const Segment& segment) const {
    const std::int64_t span = nearestSample(timeline_.spans()[segment.span].mediaBegin);
    return segment.gate == 0 ? span : std::max(span, mediaSampleOf(gates_[segment.gate - 1].at));
}

void AudioLane::append(const Segment& segment, const float* stereo, std::size_t frames) {
    const std::int64_t difference = segment.media - writePos_;
    // Через паузу и переключение канала склеивать нельзя: там известна точная граница.
    const bool glue = gluable_ && segment.span == lastSpan_ && segment.gate == lastGate_ &&
                      difference >= -kGlueSamples && difference <= kGlueSamples;
    std::int64_t position = segment.media;
    std::size_t skip = 0;
    std::size_t length = frames;
    if (glue) {
        position = writePos_;
        error_ += kSmoothing * (static_cast<double>(difference) - error_);
        int step = 0;
        if (std::fabs(error_) > kDeadband) step = std::fabs(error_) > kHurry ? 2 : 1;
        if (error_ < 0) step = -step;
        if (frames > 2) {
            length = static_cast<std::size_t>(static_cast<std::int64_t>(frames) + step);
            error_ -= step;
        }
    } else {
        error_ = 0;
        if (segment.media < writePos_) {
            skip = static_cast<std::size_t>(std::min<std::int64_t>(writePos_ - segment.media,
                                                                  static_cast<std::int64_t>(frames)));
            position = writePos_;
            length = frames - skip;
            dropped_ += static_cast<std::int64_t>(skip);
        }
    }
    if (position >= segment.limit) return;
    const std::size_t count = static_cast<std::size_t>(
        std::min<std::int64_t>(static_cast<std::int64_t>(length), segment.limit - position));
    if (count == 0) return;

    scratch_.resize(length * 2);
    // Изменение длины размазано по всему блоку линейной интерполяцией, поэтому щелчка нет.
    const double ratio = length == frames - skip || length < 2
                             ? 1.0
                             : static_cast<double>(frames - 1) / static_cast<double>(length - 1);
    for (std::size_t i = 0; i < count; ++i) {
        const double at = static_cast<double>(i) * ratio;
        const std::size_t a = std::min(static_cast<std::size_t>(at), frames - skip - 1);
        const std::size_t b = std::min(a + 1, frames - skip - 1);
        const float mix = static_cast<float>(at - static_cast<double>(a));
        for (std::size_t c = 0; c < 2; ++c) {
            const float x = stereo[(skip + a) * 2 + c], y = stereo[(skip + b) * 2 + c];
            const float v = (x + (y - x) * mix) * gain_;
            scratch_[i * 2 + c] = std::isfinite(v) ? v : 0.0f;
        }
    }

    // Далеко впереди читающего: кусок не помещается и не должен сбивать склейку следующих.
    if (position >= readPos_ + kCapacitySamples) {
        dropped_ += static_cast<std::int64_t>(count);
        gluable_ = false;
        return;
    }
    // Включение и продолжение открывают устройство заново, а это дольше команды: первый звук ложится позже границы,
    // порой посреди сигнала. К началу ролика устройство уже открыто.
    if (segment.span != lastSpan_ || segment.gate != lastGate_) {
        const std::int64_t opened = openedAt(segment);
        if (opened > 0 && position > opened) entrances_.push_back(position);
    }
    place(position, scratch_.data(), count);
    // Дальше вместимости ничего не лежит, поэтому и склеивать следующий кусок не с чем.
    writePos_ = std::min(position + static_cast<std::int64_t>(count), readPos_ + kCapacitySamples);
    lastSpan_ = segment.span;
    lastGate_ = segment.gate;
    gluable_ = true;
}

void AudioLane::place(std::int64_t mediaSample, const float* stereo, std::size_t frames) {
    if (ring_.empty()) ring_.assign(static_cast<std::size_t>(kCapacitySamples) * 2, 0.0f);
    const std::int64_t end = mediaSample + static_cast<std::int64_t>(frames);
    const std::int64_t first = std::max(mediaSample, readPos_);
    const std::int64_t last = std::min(end, readPos_ + kCapacitySamples);
    // Уже прочитанное и не поместившееся считается потерянным.
    dropped_ += static_cast<std::int64_t>(frames) - std::max<std::int64_t>(last - first, 0);
    for (std::int64_t s = first; s < last; ++s) {
        const std::size_t to = ringIndex(s), src = static_cast<std::size_t>(s - mediaSample) * 2;
        ring_[to] = stereo[src];
        ring_[to + 1] = stereo[src + 1];
    }
}

void AudioLane::clearRange(std::int64_t from, std::int64_t to) {
    if (ring_.empty()) return;
    to = std::min(to, from + kCapacitySamples);
    for (std::int64_t s = from; s < to; ++s) {
        ring_[ringIndex(s)] = 0.0f;
        ring_[ringIndex(s) + 1] = 0.0f;
    }
}

void AudioLane::cut(std::int64_t mediaSample) {
    if (writePos_ <= mediaSample) return;
    clearRange(std::max(mediaSample, readPos_), writePos_);
    std::erase_if(entrances_, [mediaSample](std::int64_t at) { return at >= mediaSample; });
    writePos_ = mediaSample;
    gluable_ = false;
}

void AudioLane::reset() {
    std::fill(ring_.begin(), ring_.end(), 0.0f);
    readPos_ = writePos_ = 0;
    entrances_.clear();
    gluable_ = false;
    error_ = 0;
    dropped_ = 0;
}

float AudioLane::fadeAt(std::int64_t sample, const std::vector<std::int64_t>& fadeOut,
                        const std::vector<std::int64_t>& fadeIn) const {
    float gain = 1.0f;
    for (const std::int64_t edge : fadeOut) {
        const std::int64_t d = edge - sample;
        if (d >= 1 && d <= kFadeSamples) gain *= static_cast<float>(d - 1) / static_cast<float>(kFadeSamples);
    }
    for (const std::int64_t edge : fadeIn) {
        const std::int64_t d = sample - edge;
        if (d >= 0 && d < kFadeSamples) gain *= static_cast<float>(d) / static_cast<float>(kFadeSamples);
    }
    return gain;
}

void AudioLane::mixInto(std::int64_t start, float* out, std::size_t frames) {
    const std::lock_guard lock(mutex_);
    const std::int64_t end = start + static_cast<std::int64_t>(frames);

    // Затухания накладываются при чтении: тогда порядок прихода буферов и команд не важен.
    std::vector<std::int64_t> fadeOut, fadeIn;
    const auto& spans = timeline_.spans();
    for (std::size_t i = 0; i < spans.size(); ++i) {
        if (i > 0) fadeIn.push_back(nearestSample(spans[i].mediaBegin));
        if (spans[i].closed) {
            fadeOut.push_back(nearestSample(spans[i].mediaBegin + (spans[i].clockEnd - spans[i].clockBegin)));
        }
    }
    if (timeline_.started()) {
        for (const Gate& gate : gates_) {
            const std::int64_t at = mediaSampleOf(gate.at);
            if (!gate.on) fadeOut.push_back(at);
            else if (at > 0) fadeIn.push_back(at);
        }
    }
    std::erase_if(entrances_, [&](std::int64_t edge) { return edge < start - kFadeSamples; });
    fadeIn.insert(fadeIn.end(), entrances_.begin(), entrances_.end());
    const auto unrelated = [&](std::int64_t edge) { return edge < start - kFadeSamples || edge > end + kFadeSamples; };
    std::erase_if(fadeOut, unrelated);
    std::erase_if(fadeIn, unrelated);

    if (!ring_.empty()) {
        const std::int64_t first = std::max(start, readPos_);
        const std::int64_t last = std::min({end, writePos_, readPos_ + kCapacitySamples});
        for (std::int64_t s = first; s < last; ++s) {
            const float gain = fadeAt(s, fadeOut, fadeIn);
            const std::size_t at = static_cast<std::size_t>(s - start) * 2;
            out[at] += ring_[ringIndex(s)] * gain;
            out[at + 1] += ring_[ringIndex(s) + 1] * gain;
        }
    }
    if (end > readPos_) {
        clearRange(readPos_, std::min(end, std::max(writePos_, readPos_)));
        readPos_ = end;
    }
}

void AudioLane::meter(const float* stereo, std::size_t frames) {
    for (std::size_t i = 0; i < frames; ++i) {
        if (meter_.empty() || meter_.back().samples >= kMeterChunk) meter_.push_back({});
        MeterChunk& chunk = meter_.back();
        for (std::size_t c = 0; c < 2; ++c) {
            const float v = std::isfinite(stereo[i * 2 + c]) ? std::fabs(stereo[i * 2 + c] * gain_) : 0.0f;
            chunk.squares += static_cast<double>(v) * v;
            chunk.peak = std::max(chunk.peak, v);
        }
        ++chunk.samples;
    }
    std::size_t total = 0;
    for (const MeterChunk& chunk : meter_) total += chunk.samples;
    while (meter_.size() > 1 && total - meter_.front().samples >= kMeterWindow) {
        total -= meter_.front().samples;
        meter_.erase(meter_.begin());
    }
    double squares = 0;
    float peak = 0;
    for (const MeterChunk& chunk : meter_) {
        squares += chunk.squares;
        peak = std::max(peak, chunk.peak);
    }
    level_.rms = std::min(1.0f, static_cast<float>(std::sqrt(squares / static_cast<double>(total * 2))));
    level_.peak = peak;
    level_.clipped = peak >= 1.0f;
}

AudioLevel AudioLane::level(Ticks now) const {
    const std::lock_guard lock(mutex_);
    // Запоздавший буфер, снятый до выключения, не должен оживлять индикатор.
    if (gates_.empty() || !gates_.back().on) return {};
    if (now - heardUntil_ > kLevelHold) return {};
    return level_;
}

bool AudioLane::receiving(Ticks now) const {
    const std::lock_guard lock(mutex_);
    if (gates_.empty() || !gates_.back().on) return false;
    return heardUntil_ > gates_.back().at && now - heardUntil_ <= kReceivingHold;
}

void AudioLane::awaitBlock() {
    const std::lock_guard lock(mutex_);
    first_ = 0;
}

Ticks AudioLane::firstBlock() const {
    const std::lock_guard lock(mutex_);
    return first_;
}

std::int64_t AudioLane::droppedSamples() const {
    const std::lock_guard lock(mutex_);
    return dropped_;
}

void softLimit(float* stereo, std::size_t frames) {
    constexpr float room = 1.0f - kLimiterKnee;
    for (std::size_t i = 0; i < frames * 2; ++i) {
        const float v = stereo[i];
        if (std::isnan(v)) {
            stereo[i] = 0.0f;
            continue;
        }
        const float a = std::fabs(v);
        if (a <= kLimiterKnee) continue;
        // Выше колена — гиперболический тангенс: наклон на стыке равен 1, предел равен 1.
        const float limited = std::min(1.0f, kLimiterKnee + room * std::tanh((a - kLimiterKnee) / room));
        stereo[i] = std::copysign(limited, v);
    }
}

void toPcm16(const float* in, std::int16_t* out, std::size_t samples) {
    for (std::size_t i = 0; i < samples; ++i) {
        const float v = std::isnan(in[i]) ? 0.0f : std::clamp(in[i], -1.0f, 1.0f);
        out[i] = static_cast<std::int16_t>(std::lround(v * 32767.0f));
    }
}

}  // namespace sk
