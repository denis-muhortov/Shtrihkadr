#include "capture_border.h"

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Security.Authorization.AppCapabilityAccess.h>

#include "../platform/journal.h"

namespace sk {
namespace {

namespace wgc = winrt::Windows::Graphics::Capture;
namespace consent = winrt::Windows::Security::Authorization::AppCapabilityAccess;

bool canHide() {
    return winrt::Windows::Foundation::Metadata::ApiInformation::IsPropertyPresent(
        L"Windows.Graphics.Capture.GraphicsCaptureSession", L"IsBorderRequired");
}

// Просьбу, высказанную до разрешения, Windows вправе пропустить, поэтому первый сеанс ждёт ответа.
// Запрос один на всю программу. Долгое молчание захват не задерживает.
void awaitAccess() {
    struct Answer {
        std::mutex mutex;
        std::condition_variable arrived;
        bool known = false;
    };
    static const std::shared_ptr<Answer> answer = [] {
        auto state = std::make_shared<Answer>();
        wgc::GraphicsCaptureAccess::RequestAccessAsync(wgc::GraphicsCaptureAccessKind::Borderless)
            .Completed([state](const auto& request, winrt::Windows::Foundation::AsyncStatus status) {
                const bool allowed = status == winrt::Windows::Foundation::AsyncStatus::Completed &&
                                     request.GetResults() == consent::AppCapabilityAccessStatus::Allowed;
                if (!allowed) journal("capture.border_kept", "denied");
                const std::lock_guard lock(state->mutex);
                state->known = true;
                state->arrived.notify_all();
            });
        return state;
    }();
    std::unique_lock lock(answer->mutex);
    if (answer->arrived.wait_for(lock, std::chrono::milliseconds(500), [] { return answer->known; })) return;
    answer->known = true;  // следующие сеансы уже не ждут
    journal("capture.border_kept", "no_answer");
}

}  // namespace

CaptureBorder captureBorder() {
    try {
        if (!canHide()) return CaptureBorder::Always;
        const auto status = consent::AppCapability::Create(L"graphicsCaptureWithoutBorder").CheckAccess();
        const bool denied = status == consent::AppCapabilityAccessStatus::DeniedByUser ||
                            status == consent::AppCapabilityAccessStatus::DeniedBySystem;
        return denied ? CaptureBorder::Denied : CaptureBorder::Hidden;
    } catch (const winrt::hresult_error&) {
        return CaptureBorder::Hidden;  // узнать не удалось: пугать нечем
    }
}

void hideCaptureBorder(const wgc::GraphicsCaptureSession& session) {
    try {
        if (!canHide()) return;
        awaitAccess();
        session.IsBorderRequired(false);
    } catch (const winrt::hresult_error&) {
        journal("capture.border_kept", "unavailable");
    }
}

}  // namespace sk
