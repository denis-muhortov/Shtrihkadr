#include "audio_capture.h"

#include <algorithm>
#include <cmath>
#include <mutex>

#include "../platform/clock.h"
#include "../platform/journal.h"
#include "wasapi_stream.h"

namespace sk {
namespace {

class Capture final : public AudioCapture {
public:
    explicit Capture(std::unique_ptr<WasapiStream> stream) : stream_(std::move(stream)) {}
    std::string deviceId() const override { return stream_->deviceId(); }

private:
    std::unique_ptr<WasapiStream> stream_;
};

// Уровень по окнам около 50 мс. Отдельный объект: поток звука может пережить владельца.
class Meter {
public:
    explicit Meter(float gain) : gain_(std::clamp(gain, 0.0f, 2.0f)) {}

    void add(const float* stereo, std::size_t frames) {
        const std::lock_guard lock(mutex_);
        for (std::size_t i = 0; i < frames * kAudioChannels; ++i) {
            const float value = stereo[i] * gain_;
            sum_ += static_cast<double>(value) * value;
            peak_ = std::max(peak_, std::fabs(value));
        }
        count_ += frames;
        if (count_ < kWindow) return;
        const double mean = sum_ / static_cast<double>(count_ * kAudioChannels);
        level_.rms = std::min(1.0f, static_cast<float>(std::sqrt(mean)));
        level_.peak = std::min(1.0f, peak_);
        level_.clipped = peak_ >= 1.0f;
        updated_ = now();
        sum_ = 0;
        peak_ = 0;
        count_ = 0;
    }

    AudioLevel level() const {
        const std::lock_guard lock(mutex_);
        // Нет свежих пакетов — это тишина, а не застывший последний уровень.
        return now() - updated_ > 300 * kTicksPerMs ? AudioLevel{} : level_;
    }

    void silence() {
        const std::lock_guard lock(mutex_);
        level_ = {};
        updated_ = 0;
    }

private:
    static constexpr std::size_t kWindow = kAudioRate / 20;

    mutable std::mutex mutex_;
    const float gain_;
    double sum_ = 0;
    float peak_ = 0;
    std::size_t count_ = 0;
    AudioLevel level_{};
    Ticks updated_ = 0;
};

class Probe final : public AudioProbe {
public:
    Probe(std::shared_ptr<Meter> meter, std::unique_ptr<WasapiStream> stream)
        : meter_(std::move(meter)), stream_(std::move(stream)) {}
    AudioLevel level() const override { return meter_->level(); }

private:
    std::shared_ptr<Meter> meter_;
    std::unique_ptr<WasapiStream> stream_;
};

}  // namespace

Result<std::unique_ptr<AudioCapture>> AudioCapture::start(AudioFlow flow, const std::string& deviceId,
                                                          std::shared_ptr<AudioLane> lane, Failed failed) {
    using Out = Result<std::unique_ptr<AudioCapture>>;
    if (!lane) return Out(ErrorCode::InvalidArgument);
    try {
        auto stream = WasapiStream::open(
            flow, deviceId,
            [lane](const float* stereo, std::size_t frames, Ticks time) { lane->push(stereo, frames, time); },
            std::move(failed));
        if (!stream) {
            journalError("audio.start", stream.error());
            return Out(stream.error());
        }
        std::unique_ptr<AudioCapture> capture = std::make_unique<Capture>(std::move(stream).value());
        return Out(std::move(capture));
    } catch (...) {
        return Out(ErrorCode::AudioFailed, static_cast<std::int32_t>(winrt::to_hresult().value));
    }
}

Result<std::unique_ptr<AudioProbe>> AudioProbe::start(AudioFlow flow, const std::string& deviceId, float gain) {
    using Out = Result<std::unique_ptr<AudioProbe>>;
    try {
        auto meter = std::make_shared<Meter>(gain);
        auto stream = WasapiStream::open(
            flow, deviceId,
            [meter](const float* stereo, std::size_t frames, Ticks) { meter->add(stereo, frames); },
            [meter](Error error) {
                journalError("audio.probe", error);
                meter->silence();
            });
        if (!stream) return Out(stream.error());
        std::unique_ptr<AudioProbe> probe = std::make_unique<Probe>(std::move(meter), std::move(stream).value());
        return Out(std::move(probe));
    } catch (...) {
        return Out(ErrorCode::AudioFailed, static_cast<std::int32_t>(winrt::to_hresult().value));
    }
}

}  // namespace sk
