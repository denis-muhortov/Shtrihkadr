#include "recorder_hooks.h"

#include <iterator>
#include <string_view>

#include "../platform/win.h"

namespace sk {
namespace {

RecorderHooks fromEnvironment() {
    RecorderHooks hooks;
    wchar_t kind[16]{};
    const DWORD length = ::GetEnvironmentVariableW(L"SK_ENCODER", kind, static_cast<DWORD>(std::size(kind)));
    if (length == 0 || length >= std::size(kind)) return hooks;
    if (std::wstring_view(kind) == L"software") hooks.encoder = EncoderKind::Software;
    if (std::wstring_view(kind) == L"hardware") hooks.encoder = EncoderKind::Hardware;
    return hooks;
}

}  // namespace

RecorderHooks& recorderHooks() {
    static RecorderHooks hooks = fromEnvironment();
    return hooks;
}

}  // namespace sk
