#include "wasapi_engine.h"

#include "../platform/clock.h"
#include "../platform/journal.h"

namespace sk {
namespace {

constexpr REFERENCE_TIME kBuffer = 2'000'000;  // 200 мс: запас на задержки планировщика
constexpr DWORD kPoll = 40;  // мс; loopback в тишине может не будить событием
constexpr int kMaxPacketsPerWake = 64;  // чтобы сигнал остановки проверялся и при потоке без пауз

Error audioError(HRESULT hr) {
    if (hr == E_ACCESSDENIED) return hrError(ErrorCode::AudioAccessDenied, hr);
    if (hr == AUDCLNT_E_DEVICE_INVALIDATED || hr == AUDCLNT_E_SERVICE_NOT_RUNNING) {
        return hrError(ErrorCode::AudioDeviceLost, hr);
    }
    return hrError(ErrorCode::AudioFailed, hr);
}

struct MixFormat {
    WAVEFORMATEX* value = nullptr;
    ~MixFormat() { ::CoTaskMemFree(value); }
};

WAVEFORMATEX ownFormat() {
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    format.nChannels = kAudioChannels;
    format.nSamplesPerSec = kAudioRate;
    format.wBitsPerSample = 32;
    format.nBlockAlign = static_cast<WORD>(kAudioChannels * sizeof(float));
    format.nAvgBytesPerSec = kAudioRate * format.nBlockAlign;
    return format;
}

}  // namespace

WasapiEngine::~WasapiEngine() {
    if (client_) client_->Stop();
    if (silenceClient_) silenceClient_->Stop();
}

Error WasapiEngine::activate(winrt::com_ptr<IAudioClient>& client) const {
    client = nullptr;
    const HRESULT hr = device_->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, client.put_void());
    return FAILED(hr) ? audioError(hr) : Error{};
}

Error WasapiEngine::start(AudioFlow flow, const std::string& deviceId) {
    winrt::com_ptr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = createDeviceEnumerator(enumerator);
    if (FAILED(hr)) return hrError(ErrorCode::AudioFailed, hr);
    hr = deviceId.empty() ? enumerator->GetDefaultAudioEndpoint(dataFlow(flow), eConsole, device_.put())
                          : enumerator->GetDevice(toWide(deviceId).c_str(), device_.put());
    if (FAILED(hr)) return hrError(ErrorCode::AudioDeviceMissing, hr);
    DWORD state = 0;
    hr = device_->GetState(&state);
    if (FAILED(hr) || state != DEVICE_STATE_ACTIVE) return hrError(ErrorCode::AudioDeviceMissing, hr);
    id_ = endpointId(device_.get());

    const bool loopback = flow == AudioFlow::Output;
    if (const Error error = initialize(loopback)) return error;

    audioReady_ = makeEvent();
    if (!audioReady_) return lastError(ErrorCode::AudioFailed);
    hr = client_->SetEventHandle(audioReady_.get());
    if (SUCCEEDED(hr)) hr = client_->GetService(__uuidof(IAudioCaptureClient), capture_.put_void());
    if (FAILED(hr)) return audioError(hr);
    if (loopback) startSilence();
    hr = client_->Start();
    return FAILED(hr) ? audioError(hr) : Error{};
}

Error WasapiEngine::initialize(bool loopback) {
    const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | (loopback ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0u);
    if (const Error error = activate(client_)) return error;
    const WAVEFORMATEX wanted = ownFormat();
    HRESULT hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                     flags | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                         AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                     kBuffer, 0, &wanted, nullptr);
    if (SUCCEEDED(hr)) {
        converter_ = StereoConverter::create(wanted);
        return converter_ ? Error{} : Error{ErrorCode::AudioFailed, 0};
    }
    if (hr == E_ACCESSDENIED) return audioError(hr);

    // После неудачной инициализации клиент не годится: берём новый и работаем в mix format.
    if (const Error error = activate(client_)) return error;
    MixFormat mix;
    hr = client_->GetMixFormat(&mix.value);
    if (FAILED(hr)) return audioError(hr);
    converter_ = StereoConverter::create(*mix.value);
    if (!converter_) return hrError(ErrorCode::AudioFailed, AUDCLNT_E_UNSUPPORTED_FORMAT);
    hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, kBuffer, 0, mix.value, nullptr);
    return FAILED(hr) ? audioError(hr) : Error{};
}

// Без активного вывода loopback может не отдавать пакетов и сбивать метки времени.
// Тихий поток — подстраховка: его отказ захвату не мешает.
void WasapiEngine::startSilence() {
    winrt::com_ptr<IAudioClient> client;
    winrt::com_ptr<IAudioRenderClient> render;
    MixFormat mix;
    UINT32 frames = 0;
    BYTE* data = nullptr;
    if (activate(client)) return;
    HRESULT hr = client->GetMixFormat(&mix.value);
    if (SUCCEEDED(hr)) hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, kBuffer, 0, mix.value, nullptr);
    if (SUCCEEDED(hr)) hr = client->GetBufferSize(&frames);
    if (SUCCEEDED(hr)) hr = client->GetService(__uuidof(IAudioRenderClient), render.put_void());
    if (SUCCEEDED(hr)) hr = render->GetBuffer(frames, &data);
    if (SUCCEEDED(hr)) hr = render->ReleaseBuffer(frames, AUDCLNT_BUFFERFLAGS_SILENT);
    if (SUCCEEDED(hr)) hr = client->Start();
    if (FAILED(hr)) {
        journalError("audio.silence", hrError(ErrorCode::AudioFailed, hr));
        return;
    }
    silenceClient_ = std::move(client);
    silence_ = std::move(render);
    silenceFrames_ = frames;
}

void WasapiEngine::feedSilence() {
    if (!silence_) return;
    UINT32 padding = 0;
    BYTE* data = nullptr;
    if (FAILED(silenceClient_->GetCurrentPadding(&padding)) || padding >= silenceFrames_) return;
    const UINT32 free = silenceFrames_ - padding;
    if (SUCCEEDED(silence_->GetBuffer(free, &data))) silence_->ReleaseBuffer(free, AUDCLNT_BUFFERFLAGS_SILENT);
}

Error WasapiEngine::drain(const WasapiStream::Sink& sink) {
    for (int packet = 0; packet < kMaxPacketsPerWake; ++packet) {
        UINT32 size = 0;
        HRESULT hr = capture_->GetNextPacketSize(&size);
        if (FAILED(hr)) return audioError(hr);
        if (size == 0) break;

        BYTE* data = nullptr;
        UINT32 frames = 0;
        DWORD flags = 0;
        UINT64 position = 0, qpc = 0;
        hr = capture_->GetBuffer(&data, &frames, &flags, &position, &qpc);
        if (hr == AUDCLNT_S_BUFFER_EMPTY) break;
        if (FAILED(hr)) return audioError(hr);

        const Ticks estimate = now() - static_cast<Ticks>(frames) * kTicksPerSecond / converter_->sourceRate();
        Ticks time = static_cast<Ticks>(qpc);
        // Метке, далёкой от текущих часов, не доверяем: такое бывает у виртуальных драйверов.
        const bool broken = (flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) != 0 || time <= 0 ||
                            time > estimate + 5 * kTicksPerSecond || time < estimate - 5 * kTicksPerSecond;
        if (broken) time = estimate;
        if ((flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) != 0) converter_->reset();

        const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
        const double shift = converter_->convert(silent ? nullptr : data, frames, block_);
        hr = capture_->ReleaseBuffer(frames);
        if (FAILED(hr)) return audioError(hr);
        if (!block_.empty()) {
            sink(block_.data(), block_.size() / kAudioChannels,
                 time + static_cast<Ticks>(shift * static_cast<double>(kTicksPerSecond)));
        }
    }
    return {};
}

Error WasapiEngine::loop(HANDLE stop, const WasapiStream::Sink& sink) {
    const HANDLE handles[] = {stop, audioReady_.get()};
    for (;;) {
        const DWORD wait = ::WaitForMultipleObjects(2, handles, FALSE, kPoll);
        if (wait == WAIT_OBJECT_0) return {};
        if (wait == WAIT_FAILED) return lastError(ErrorCode::AudioFailed);
        feedSilence();
        if (const Error error = drain(sink)) return error;
    }
}

}  // namespace sk
