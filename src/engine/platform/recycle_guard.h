#pragma once
// Внутреннее для moveToRecycleBin. Если корзина для файла недоступна (сетевой диск, выключена,
// файл слишком велик), оболочка при FOF_NOCONFIRMATION удалила бы его навсегда — это запрещаем.
#include "win.h"  // раньше shobjidl.h: NOMINMAX и unknwn.h

#include <shobjidl.h>

namespace sk {

class RecycleGuard : public winrt::implements<RecycleGuard, IFileOperationProgressSink> {
public:
    bool refused() const { return refused_; }
    HRESULT result() const { return result_; }

    HRESULT __stdcall PreDeleteItem(DWORD flags, IShellItem*) noexcept override {
        if ((flags & static_cast<DWORD>(TSF_DELETE_RECYCLE_IF_POSSIBLE)) != 0) return S_OK;
        refused_ = true;
        return E_ABORT;
    }
    HRESULT __stdcall PostDeleteItem(DWORD, IShellItem*, HRESULT deleted, IShellItem*) noexcept override {
        if (FAILED(deleted)) result_ = deleted;
        return S_OK;
    }

    HRESULT __stdcall StartOperations() noexcept override { return S_OK; }
    HRESULT __stdcall FinishOperations(HRESULT) noexcept override { return S_OK; }
    HRESULT __stdcall PreRenameItem(DWORD, IShellItem*, LPCWSTR) noexcept override { return S_OK; }
    HRESULT __stdcall PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) noexcept override {
        return S_OK;
    }
    HRESULT __stdcall PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) noexcept override { return S_OK; }
    HRESULT __stdcall PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) noexcept override {
        return S_OK;
    }
    HRESULT __stdcall PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) noexcept override { return S_OK; }
    HRESULT __stdcall PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) noexcept override {
        return S_OK;
    }
    HRESULT __stdcall PreNewItem(DWORD, IShellItem*, LPCWSTR) noexcept override { return S_OK; }
    HRESULT __stdcall PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT,
                                  IShellItem*) noexcept override {
        return S_OK;
    }
    HRESULT __stdcall UpdateProgress(UINT, UINT) noexcept override { return S_OK; }
    HRESULT __stdcall ResetTimer() noexcept override { return S_OK; }
    HRESULT __stdcall PauseTimer() noexcept override { return S_OK; }
    HRESULT __stdcall ResumeTimer() noexcept override { return S_OK; }

private:
    bool refused_ = false;
    HRESULT result_ = S_OK;
};

}  // namespace sk
