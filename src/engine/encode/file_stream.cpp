#include "file_stream.h"

#include <algorithm>
#include <cstring>

namespace sk {
namespace {

OVERLAPPED at(std::uint64_t position) {
    OVERLAPPED place{};
    place.Offset = static_cast<DWORD>(position);
    place.OffsetHigh = static_cast<DWORD>(position >> 32);
    return place;
}

}  // namespace

HRESULT FileStream::open(const std::filesystem::path& file) {
    const std::lock_guard lock(mutex_);
    file_.reset(::CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr));
    position_ = size_ = 0;
    error_ = S_OK;
    if (!file_) failed();
    return error_;
}

HRESULT FileStream::flush() {
    const std::lock_guard lock(mutex_);
    if (usable() && !::FlushFileBuffers(file_.get())) failed();
    return error_;
}

HRESULT FileStream::error() const {
    const std::lock_guard lock(mutex_);
    return error_;
}

void FileStream::close() {
    const std::lock_guard lock(mutex_);
    file_.reset();
}

void FileStream::failed() {
    const DWORD code = ::GetLastError();
    if (SUCCEEDED(error_)) error_ = code ? HRESULT_FROM_WIN32(code) : E_FAIL;
}

HRESULT FileStream::Read(void* data, ULONG size, ULONG* done) noexcept {
    if (!data) return STG_E_INVALIDPOINTER;
    const std::lock_guard lock(mutex_);
    const auto wanted = static_cast<DWORD>((std::min<std::uint64_t>)(size, size_ > position_ ? size_ - position_ : 0));
    DWORD count = wanted;
    if (usable() && wanted) {
        OVERLAPPED place = at(position_);
        if (!::ReadFile(file_.get(), data, wanted, &count, &place)) failed();
    }
    if (!usable()) {
        std::memset(data, 0, wanted);
        count = wanted;
    }
    position_ += count;
    if (done) *done = count;
    return count == size ? S_OK : S_FALSE;
}

HRESULT FileStream::Write(const void* data, ULONG size, ULONG* done) noexcept {
    if (!data) return STG_E_INVALIDPOINTER;
    const std::lock_guard lock(mutex_);
    if (usable() && size) {
        OVERLAPPED place = at(position_);
        DWORD count = 0;
        const bool written = ::WriteFile(file_.get(), data, size, &count, &place) != FALSE;
        if (written && count != size) ::SetLastError(ERROR_DISK_FULL);  // записана только часть: места больше нет
        if (!written || count != size) failed();
    }
    position_ += size;
    size_ = (std::max)(size_, position_);
    if (done) *done = size;
    return S_OK;
}

HRESULT FileStream::Seek(LARGE_INTEGER move, DWORD origin, ULARGE_INTEGER* position) noexcept {
    const std::lock_guard lock(mutex_);
    std::int64_t from = 0;
    if (origin == STREAM_SEEK_CUR) from = static_cast<std::int64_t>(position_);
    else if (origin == STREAM_SEEK_END) from = static_cast<std::int64_t>(size_);
    else if (origin != STREAM_SEEK_SET) return STG_E_INVALIDFUNCTION;
    if (from + move.QuadPart < 0) return STG_E_INVALIDFUNCTION;
    position_ = static_cast<std::uint64_t>(from + move.QuadPart);
    if (position) position->QuadPart = position_;
    return S_OK;
}

HRESULT FileStream::SetSize(ULARGE_INTEGER size) noexcept {
    const std::lock_guard lock(mutex_);
    if (usable()) {
        FILE_END_OF_FILE_INFO end{};
        end.EndOfFile.QuadPart = static_cast<LONGLONG>(size.QuadPart);
        if (!::SetFileInformationByHandle(file_.get(), FileEndOfFileInfo, &end, sizeof(end))) failed();
    }
    size_ = size.QuadPart;
    return S_OK;
}

HRESULT FileStream::Stat(STATSTG* info, DWORD) noexcept {
    if (!info) return STG_E_INVALIDPOINTER;
    const std::lock_guard lock(mutex_);
    *info = {};  // имени нет: диагностика не должна видеть путей
    info->type = STGTY_STREAM;
    info->cbSize.QuadPart = size_;
    info->grfMode = STGM_READWRITE | STGM_SHARE_DENY_WRITE;  // по этому полю поток считается доступным для записи
    return S_OK;
}

}  // namespace sk
