#include "error.h"

namespace sk {

// Без default: при добавлении кода компилятор напомнит дать ему имя.
const char* errorName(ErrorCode code) {
    switch (code) {
        case ErrorCode::None: return "None";
        case ErrorCode::Cancelled: return "Cancelled";
        case ErrorCode::InvalidArgument: return "InvalidArgument";
        case ErrorCode::NotSupported: return "NotSupported";
        case ErrorCode::MediaMissing: return "MediaMissing";
        case ErrorCode::SourceUnavailable: return "SourceUnavailable";
        case ErrorCode::SourceMinimized: return "SourceMinimized";
        case ErrorCode::CaptureDenied: return "CaptureDenied";
        case ErrorCode::CaptureFailed: return "CaptureFailed";
        case ErrorCode::GraphicsDeviceLost: return "GraphicsDeviceLost";
        case ErrorCode::MaskGeometryChanged: return "MaskGeometryChanged";
        case ErrorCode::MaskFailed: return "MaskFailed";
        case ErrorCode::EncoderUnavailable: return "EncoderUnavailable";
        case ErrorCode::EncoderFailed: return "EncoderFailed";
        case ErrorCode::MuxFailed: return "MuxFailed";
        case ErrorCode::VerifyFailed: return "VerifyFailed";
        case ErrorCode::AudioDeviceMissing: return "AudioDeviceMissing";
        case ErrorCode::AudioAccessDenied: return "AudioAccessDenied";
        case ErrorCode::AudioDeviceLost: return "AudioDeviceLost";
        case ErrorCode::AudioFailed: return "AudioFailed";
        case ErrorCode::FolderUnavailable: return "FolderUnavailable";
        case ErrorCode::AccessDenied: return "AccessDenied";
        case ErrorCode::DiskFull: return "DiskFull";
        case ErrorCode::FileExists: return "FileExists";
        case ErrorCode::FileFailed: return "FileFailed";
        case ErrorCode::ClipboardBusy: return "ClipboardBusy";
        case ErrorCode::Corrupted: return "Corrupted";
        case ErrorCode::Busy: return "Busy";
    }
    return "Unknown";
}

}  // namespace sk
