#include "capture_border.h"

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

// Согласие нужно одно на всю программу. Ждать его незачем: Windows сверяется с ним, когда рисует рамку.
void requestAccess() {
    static std::once_flag asked;
    std::call_once(asked, [] {
        wgc::GraphicsCaptureAccess::RequestAccessAsync(wgc::GraphicsCaptureAccessKind::Borderless)
            .Completed([](const auto& request, winrt::Windows::Foundation::AsyncStatus status) {
                const bool allowed = status == winrt::Windows::Foundation::AsyncStatus::Completed &&
                                     request.GetResults() == consent::AppCapabilityAccessStatus::Allowed;
                if (!allowed) journal("capture.border_kept", "denied");
            });
    });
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
        requestAccess();
        session.IsBorderRequired(false);
    } catch (const winrt::hresult_error&) {
        journal("capture.border_kept", "unavailable");
    }
}

}  // namespace sk
