// Фасад непрерывного захвата и однократный снимок.
#include "frame_source.h"

#include <atomic>
#include <new>
#include <utility>

#include "frame_stream.h"

namespace sk {
namespace {

class WgcFrameSource final : public FrameSource {
public:
    explicit WgcFrameSource(std::shared_ptr<FrameStream> stream) : stream_(std::move(stream)) {}
    ~WgcFrameSource() override { stream_->stop(); }

    std::optional<SourceFrame> latest() const override { return stream_->latest(); }
    Result<SourceFrame> waitFresh(Ticks notBefore, int timeoutMs) override {
        return stream_->waitFresh(notBefore, timeoutMs);
    }
    TargetState state() const override { return stream_->state(); }
    void stop() override { stream_->stop(); }

private:
    const std::shared_ptr<FrameStream> stream_;
};

}  // namespace

bool FrameSource::supported() {
    // Каждый вопрос обращается к службе захвата Windows, а ответ за время работы не меняется.
    static std::atomic<bool> known{false};
    if (known) return true;
    try {
        known = winrt::Windows::Graphics::Capture::GraphicsCaptureSession::IsSupported();
        return known;
    } catch (const winrt::hresult_error&) {
        return false;  // нет самого API: это и есть ответ «не поддерживается»
    }
}

Result<std::unique_ptr<FrameSource>> FrameSource::open(std::shared_ptr<GraphicsDevice> device,
                                                       const CaptureTarget& target, Callback callback) {
    try {
        if (!device || target.kind == TargetKind::None) return Error{ErrorCode::InvalidArgument};
        if (!supported()) return Error{ErrorCode::NotSupported};
        const TargetState state = inspectTarget(target);
        if (state.status == TargetStatus::Gone) return Error{ErrorCode::SourceUnavailable};
        if (state.status == TargetStatus::Minimized) return Error{ErrorCode::SourceMinimized};

        auto stream = std::make_shared<FrameStream>(std::move(device), target, std::move(callback));
        if (const Error error = stream->start()) {
            stream->stop();
            return error;
        }
        return std::unique_ptr<FrameSource>(std::make_unique<WgcFrameSource>(std::move(stream)));
    } catch (const winrt::hresult_error& error) {
        return hrError(ErrorCode::CaptureFailed, error.code());
    } catch (const std::bad_alloc&) {
        return hrError(ErrorCode::CaptureFailed, E_OUTOFMEMORY);
    }
}

Result<SourceFrame> captureOnce(const std::shared_ptr<GraphicsDevice>& device, const CaptureTarget& target,
                                int timeoutMs) {
    auto source = FrameSource::open(device, target, nullptr);
    if (!source) return source.error();
    auto frame = (*source)->waitFresh(0, timeoutMs);
    (*source)->stop();
    return frame;
}

}  // namespace sk
