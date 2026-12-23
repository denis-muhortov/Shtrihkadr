#include "clipboard_access.h"

#include <cstring>

namespace sk {

ClipboardSession::ClipboardSession(HWND owner) {
    if (owner == nullptr) {
        // Без окна-владельца EmptyClipboard приводит к отказу SetClipboardData.
        ownWindow_ = ::CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
        owner = ownWindow_;
    }
    DWORD code = ERROR_SUCCESS;
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (::OpenClipboard(owner)) {
            open_ = true;
            break;
        }
        code = ::GetLastError();
        if (attempt < 4) ::Sleep(40);
    }
    if (open_ && ::EmptyClipboard()) return;
    if (open_) code = ::GetLastError();
    error_ = Error{ErrorCode::ClipboardBusy, static_cast<std::int32_t>(code)};
}

ClipboardSession::~ClipboardSession() {
    if (open_) ::CloseClipboard();
    if (ownWindow_ != nullptr) ::DestroyWindow(ownWindow_);
}

Error ClipboardSession::set(UINT format, const void* data, std::size_t size) {
    if (error_) return error_;
    if (format == 0 || size == 0) return Error{ErrorCode::InvalidArgument, 0};
    HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, size);
    if (memory == nullptr) return lastError(ErrorCode::FileFailed);
    void* target = ::GlobalLock(memory);
    if (target == nullptr) {
        const Error error = lastError(ErrorCode::FileFailed);
        ::GlobalFree(memory);
        return error;
    }
    std::memcpy(target, data, size);
    ::GlobalUnlock(memory);
    if (::SetClipboardData(format, memory) == nullptr) {
        const Error error = lastError(ErrorCode::ClipboardBusy);
        ::GlobalFree(memory);
        return error;
    }
    return {};  // блоком теперь владеет система
}

}  // namespace sk
