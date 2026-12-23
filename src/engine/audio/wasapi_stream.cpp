#include "wasapi_stream.h"

#include "../platform/win.h"

#include <avrt.h>

#include <atomic>
#include <system_error>

#include "../platform/journal.h"
#include "wasapi_engine.h"

namespace sk {
namespace {

constexpr DWORD kStartTimeout = 5'000;
constexpr DWORD kStopTimeout = 3'000;

class ProAudioPriority {
public:
    ProAudioPriority() : task_(::AvSetMmThreadCharacteristicsW(L"Pro Audio", &index_)) {}
    ~ProAudioPriority() {
        if (task_ != nullptr) ::AvRevertMmThreadCharacteristics(task_);
    }
    ProAudioPriority(const ProAudioPriority&) = delete;
    ProAudioPriority& operator=(const ProAudioPriority&) = delete;

private:
    DWORD index_ = 0;
    HANDLE task_;  // без службы MMCSS остаётся обычный приоритет
};

}  // namespace

// Всё, чего касается поток, живёт здесь: если драйвер завис и поток отсоединён,
// память остаётся действительной.
struct WasapiStream::Shared {
    AudioFlow flow = AudioFlow::Output;
    std::string requested;
    std::string id;
    Sink sink;
    Failed failed;
    UniqueEvent stop = makeEvent(true);
    UniqueEvent ready = makeEvent(true);
    UniqueEvent done = makeEvent(true);
    Error startError{};
    std::atomic<bool> abandoned{false};
};

WasapiStream::WasapiStream(std::shared_ptr<Shared> shared) : shared_(std::move(shared)) {}

const std::string& WasapiStream::deviceId() const { return shared_->id; }

void WasapiStream::run(const std::shared_ptr<Shared>& shared) {
    {
        const ComScope com;
        const ProAudioPriority priority;
        bool started = false;
        Error error;
        try {
            WasapiEngine engine;  // освобождается раньше COM
            error = engine.start(shared->flow, shared->requested);
            shared->startError = error;
            shared->id = engine.id();
            ::SetEvent(shared->ready.get());
            started = true;
            if (!error) error = engine.loop(shared->stop.get(), shared->sink);
        } catch (...) {
            error = Error{ErrorCode::AudioFailed, static_cast<std::int32_t>(winrt::to_hresult().value)};
        }
        if (!started) {
            shared->startError = error;
            ::SetEvent(shared->ready.get());
        } else if (error && !shared->startError && !shared->abandoned && shared->failed) {
            try {
                shared->failed(error);
            } catch (...) {
                journalError("audio.callback", error);
            }
        }
    }
    ::SetEvent(shared->done.get());
}

Result<std::unique_ptr<WasapiStream>> WasapiStream::open(AudioFlow flow, const std::string& deviceId, Sink sink,
                                                         Failed failed) {
    using Out = Result<std::unique_ptr<WasapiStream>>;
    try {
        auto shared = std::make_shared<Shared>();
        if (!shared->stop || !shared->ready || !shared->done) return Out(lastError(ErrorCode::AudioFailed));
        shared->flow = flow;
        shared->requested = deviceId;
        shared->sink = std::move(sink);
        shared->failed = std::move(failed);

        std::unique_ptr<WasapiStream> stream(new WasapiStream(shared));
        stream->thread_ = std::thread([shared] { run(shared); });
        if (::WaitForSingleObject(shared->ready.get(), kStartTimeout) != WAIT_OBJECT_0) {
            shared->abandoned = true;
            return Out(ErrorCode::AudioFailed, static_cast<std::int32_t>(HRESULT_FROM_WIN32(ERROR_TIMEOUT)));
        }
        if (shared->startError) return Out(shared->startError);
        return Out(std::move(stream));
    } catch (const std::system_error& failure) {
        return Out(ErrorCode::AudioFailed, static_cast<std::int32_t>(failure.code().value()));
    } catch (const std::bad_alloc&) {
        return Out(ErrorCode::AudioFailed, static_cast<std::int32_t>(E_OUTOFMEMORY));
    }
}

WasapiStream::~WasapiStream() {
    if (!thread_.joinable()) return;
    ::SetEvent(shared_->stop.get());
    // Из собственного callback ждать себя нельзя; зависший драйвер не должен держать интерфейс.
    const bool self = thread_.get_id() == std::this_thread::get_id();
    if (!self && ::WaitForSingleObject(shared_->done.get(), kStopTimeout) == WAIT_OBJECT_0) {
        thread_.join();
        return;
    }
    shared_->abandoned = true;
    thread_.detach();
}

}  // namespace sk
