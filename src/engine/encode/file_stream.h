#pragma once
// Файл, в который пишет Media Foundation. Свой поток нужен из-за отказов диска: запись MP4 о них молчит,
// а её завершение ждёт вечно. Здесь отказ запоминается, но наружу в Media Foundation не выходит.
#include <objidl.h>

#include <filesystem>
#include <mutex>

#include "mf_util.h"

namespace sk {

class FileStream : public winrt::implements<FileStream, IStream> {
public:
    // Новый файл; прежний с тем же именем стирается.
    HRESULT open(const std::filesystem::path& file);
    // Довести записанное до диска. Без этого Windows держит часть в памяти, и отказ (флешку выдернули,
    // пропала сеть) случился бы уже после того, как ролик назван сохранённым.
    HRESULT flush();
    // Первый отказ диска. После него запись только делает вид, что идёт, и файл непригоден.
    HRESULT error() const;
    // Освобождает файл, даже если поток ещё кто-то держит.
    void close();

    HRESULT __stdcall Read(void* data, ULONG size, ULONG* done) noexcept override;
    HRESULT __stdcall Write(const void* data, ULONG size, ULONG* done) noexcept override;
    HRESULT __stdcall Seek(LARGE_INTEGER move, DWORD origin, ULARGE_INTEGER* position) noexcept override;
    HRESULT __stdcall SetSize(ULARGE_INTEGER size) noexcept override;
    HRESULT __stdcall Stat(STATSTG* info, DWORD flags) noexcept override;
    HRESULT __stdcall Commit(DWORD) noexcept override { return S_OK; }
    HRESULT __stdcall CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) noexcept override { return E_NOTIMPL; }
    HRESULT __stdcall Revert() noexcept override { return E_NOTIMPL; }
    HRESULT __stdcall LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) noexcept override { return E_NOTIMPL; }
    HRESULT __stdcall UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) noexcept override { return E_NOTIMPL; }
    HRESULT __stdcall Clone(IStream**) noexcept override { return E_NOTIMPL; }

private:
    bool usable() const { return SUCCEEDED(error_) && file_; }
    void failed();  // запомнить GetLastError

    mutable std::mutex mutex_;  // Media Foundation пишет из своих рабочих потоков
    UniqueFile file_;
    std::uint64_t position_ = 0;
    std::uint64_t size_ = 0;
    HRESULT error_ = S_OK;
};

}  // namespace sk
