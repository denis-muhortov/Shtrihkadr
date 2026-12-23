#include "mf_util.h"

namespace sk {
namespace {

// Библиотеки подключены через /DELAYLOAD: без Media Feature Pack первый вызов закончился бы
// SEH-исключением. Поэтому сначала убеждаемся, что они загружаются, и только из System32.
bool mediaLibrariesPresent() {
    static const bool present = [] {
        for (const wchar_t* name : {L"mfplat.dll", L"mfreadwrite.dll", L"mf.dll"}) {
            // Дескрипторы намеренно не освобождаются: модули нужны до конца процесса.
            if (!::LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) return false;
        }
        return true;
    }();
    return present;
}

}  // namespace

Error startMediaFoundation() {
    if (!mediaLibrariesPresent()) return Error{ErrorCode::MediaMissing, static_cast<std::int32_t>(ERROR_MOD_NOT_FOUND)};
    const HRESULT hr = ::MFStartup(MF_VERSION, MFSTARTUP_LITE);
    return FAILED(hr) ? mfError(ErrorCode::MediaMissing, hr) : Error{};
}

MediaFoundationScope::~MediaFoundationScope() {
    if (!error_) ::MFShutdown();
}

}  // namespace sk
