// Реализация автозапуска только для MSIX. Настройки вызывают её из фоновой очереди MTA.
#include "engine/platform/autostart.h"

#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>

#include "engine/platform/journal.h"

namespace sk {
namespace {
using winrt::Windows::ApplicationModel::StartupTask;
using winrt::Windows::ApplicationModel::StartupTaskState;

StartupTask loginTask() { return StartupTask::GetAsync(L"ShtrihkadrLogin").get(); }

AutostartState asSetting(StartupTaskState state) {
    switch (state) {
        case StartupTaskState::Enabled:
        case StartupTaskState::EnabledByPolicy: return AutostartState::On;
        case StartupTaskState::Disabled: return AutostartState::Off;
        default: return AutostartState::DisabledByWindows;
    }
}
}  // namespace

AutostartState autostartState() {
    try {
        return asSetting(loginTask().State());
    } catch (const winrt::hresult_error& e) {
        journalError("startup.read_failed", hrError(ErrorCode::FileFailed, e.code()));
        return AutostartState::DisabledByWindows;
    }
}

Error setAutostart(bool enabled) {
    try {
        auto task = loginTask();
        const auto before = task.State();
        if (asSetting(before) == (enabled ? AutostartState::On : AutostartState::Off)) return {};
        if (before != StartupTaskState::Enabled && before != StartupTaskState::Disabled)
            return hrError(ErrorCode::AccessDenied, E_ACCESSDENIED);
        if (!enabled) task.Disable();
        const auto after = enabled ? task.RequestEnableAsync().get() : task.State();
        if (asSetting(after) != (enabled ? AutostartState::On : AutostartState::Off))
            return hrError(ErrorCode::AccessDenied, E_ACCESSDENIED);
        journal("startup.changed", enabled ? "on" : "off");
        return {};
    } catch (const winrt::hresult_error& e) {
        const auto error = hrError(ErrorCode::FileFailed, e.code());
        journalError("startup.write_failed", error);
        return error;
    }
}
}  // namespace sk
