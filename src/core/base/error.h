#pragma once
#include <cstdint>
#include <string>
#include <utility>

namespace sk {

// Категории ошибок. Попадают в локальный журнал, поэтому не содержат путей, заголовков окон и текста.
enum class ErrorCode : std::uint16_t {
    None = 0,
    Cancelled,
    InvalidArgument,
    NotSupported,        // функция недоступна в этой версии Windows
    MediaMissing,        // нет Media Foundation (Windows N)
    SourceUnavailable,   // объект захвата исчез
    SourceMinimized,
    CaptureDenied,
    CaptureFailed,
    GraphicsDeviceLost,
    MaskGeometryChanged, // маски не проверены для новой геометрии: кадр выдавать нельзя
    MaskFailed,
    EncoderUnavailable,
    EncoderFailed,
    MuxFailed,
    VerifyFailed,        // собранный файл не прошёл проверку
    AudioDeviceMissing,
    AudioAccessDenied,
    AudioDeviceLost,
    AudioFailed,
    FolderUnavailable,
    AccessDenied,
    DiskFull,
    FileExists,
    FileFailed,
    ClipboardBusy,
    Corrupted,
    Busy,
};

const char* errorName(ErrorCode code);  // стабильное имя для журнала, латиницей

struct Error {
    ErrorCode code = ErrorCode::None;
    std::int32_t native = 0;  // HRESULT или код Win32

    explicit operator bool() const { return code != ErrorCode::None; }
    bool operator==(const Error&) const = default;
};

// Значение либо ошибка. Исключения не пересекают границы модулей движка.
template <class T>
class Result {
public:
    Result(T value) : value_(std::move(value)) {}
    Result(Error error) : error_(error) {}
    Result(ErrorCode code, std::int32_t native = 0) : error_{code, native} {}

    bool ok() const { return error_.code == ErrorCode::None; }
    explicit operator bool() const { return ok(); }
    const Error& error() const { return error_; }
    T& value() & { return value_; }
    const T& value() const& { return value_; }
    T&& value() && { return std::move(value_); }
    T* operator->() { return &value_; }
    const T* operator->() const { return &value_; }
    T& operator*() & { return value_; }
    const T& operator*() const& { return value_; }

private:
    T value_{};
    Error error_{};
};

}  // namespace sk
