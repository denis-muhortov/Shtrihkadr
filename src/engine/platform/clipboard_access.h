#pragma once
// Внутреннее: открытый буфер обмена для копирования файлов и картинок.
#include <cstddef>

#include "win.h"

namespace sk {

// Открывает буфер (до 5 попыток с паузой 40 мс) и закрывает в деструкторе.
class ClipboardSession {
public:
    explicit ClipboardSession(HWND owner);
    ~ClipboardSession();
    ClipboardSession(const ClipboardSession&) = delete;
    ClipboardSession& operator=(const ClipboardSession&) = delete;

    Error error() const { return error_; }  // ClipboardBusy, если открыть или очистить не удалось
    Error set(UINT format, const void* data, std::size_t size);

private:
    HWND ownWindow_ = nullptr;
    bool open_ = false;
    Error error_{};
};

}  // namespace sk
