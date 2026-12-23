#include "shell.h"

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <cstring>
#include <system_error>
#include <thread>
#include <vector>

#include "clipboard_access.h"
#include "recycle_guard.h"

namespace sk {
namespace {

std::filesystem::path preferred(std::filesystem::path path) {
    path.make_preferred();  // разбор имён оболочки не принимает прямые черты
    return path;
}

Error execute(const wchar_t* target) {
    const ComScope com;
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpFile = target;
    info.nShow = SW_SHOWNORMAL;
    if (!::ShellExecuteExW(&info)) return lastError(ErrorCode::FileFailed);
    return {};
}

HRESULT recycle(const std::filesystem::path& file, bool& refused) {
    winrt::com_ptr<IFileOperation> operation;
    HRESULT hr = ::CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(operation.put()));
    if (FAILED(hr)) return hr;
    hr = operation->SetOperationFlags(FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI |
                                      FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE);
    if (FAILED(hr)) return hr;
    winrt::com_ptr<IShellItem> item;
    hr = ::SHCreateItemFromParsingName(file.c_str(), nullptr, IID_PPV_ARGS(item.put()));
    if (FAILED(hr)) return hr;
    const auto guard = winrt::make_self<RecycleGuard>();
    hr = operation->DeleteItem(item.get(), guard.get());
    if (FAILED(hr)) return hr;
    hr = operation->PerformOperations();
    refused = guard->refused();
    if (FAILED(hr)) return hr;
    BOOL aborted = FALSE;
    hr = operation->GetAnyOperationsAborted(&aborted);
    if (SUCCEEDED(hr) && aborted) hr = E_ABORT;
    return FAILED(hr) ? hr : guard->result();
}

}  // namespace

Error openWithDefaultApp(const std::filesystem::path& file) {
    const std::filesystem::path path = preferred(file);
    if (::GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return lastError(ErrorCode::FileFailed);
    return execute(path.c_str());
}

Error openFolder(const std::filesystem::path& folder) {
    const std::filesystem::path path = preferred(folder);
    const DWORD attributes = ::GetFileAttributesW(path.c_str());
    // Проверка заодно не даёт «открыть папку» запустить файл.
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        return Error{ErrorCode::FolderUnavailable, ERROR_DIRECTORY};
    }
    // Без завершающей черты оболочка может предпочесть соседний «имя.exe» самой папке.
    const std::filesystem::path directory = path / L"";
    return execute(directory.c_str());
}

Error openSettingsUri(const wchar_t* uri) {
    constexpr wchar_t kScheme[] = L"ms-settings:";
    if (uri == nullptr || ::wcsncmp(uri, kScheme, ::wcslen(kScheme)) != 0) {
        return Error{ErrorCode::InvalidArgument, 0};
    }
    return execute(uri);
}

Error revealInExplorer(const std::filesystem::path& file) {
    const std::filesystem::path path = preferred(file);
    const ComScope com;
    PIDLIST_ABSOLUTE id = nullptr;
    HRESULT hr = ::SHParseDisplayName(path.c_str(), nullptr, &id, 0, nullptr);
    if (FAILED(hr) || id == nullptr) return hrError(ErrorCode::FileFailed, FAILED(hr) ? hr : E_FAIL);
    hr = ::SHOpenFolderAndSelectItems(id, 0, nullptr, 0);
    ::CoTaskMemFree(id);
    return FAILED(hr) ? hrError(ErrorCode::FileFailed, hr) : Error{};
}

Error moveToRecycleBin(const std::filesystem::path& file) {
    const std::filesystem::path path = preferred(file);
    if (::GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return lastError(ErrorCode::FileFailed);
    HRESULT hr = E_FAIL;
    bool refused = false;
    try {
        // IFileOperation работает только в STA, а апартамент вызывающего неизвестен.
        std::thread worker([&path, &hr, &refused] {
            const HRESULT com = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            if (FAILED(com)) {
                hr = com;
                return;
            }
            try {
                hr = recycle(path, refused);
            } catch (...) {
                hr = winrt::to_hresult();
            }
            ::CoUninitialize();
        });
        worker.join();
    } catch (const std::system_error&) {
        return Error{ErrorCode::FileFailed, ERROR_NOT_ENOUGH_MEMORY};
    }
    if (refused) return Error{ErrorCode::NotSupported, static_cast<std::int32_t>(hr)};  // корзины здесь нет
    if (FAILED(hr)) return hrError(ErrorCode::FileFailed, hr);
    if (::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return Error{ErrorCode::FileFailed, 0};
    return {};
}

Error copyFileToClipboard(HWND owner, const std::filesystem::path& file) {
    const std::filesystem::path path = preferred(file);
    if (::GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return lastError(ErrorCode::FileFailed);
    const std::wstring& name = path.native();
    // DROPFILES, затем список путей с двумя завершающими нулями.
    std::vector<BYTE> block(sizeof(DROPFILES) + (name.size() + 2) * sizeof(wchar_t), 0);
    DROPFILES header{};
    header.pFiles = sizeof(DROPFILES);
    header.fWide = TRUE;
    std::memcpy(block.data(), &header, sizeof(header));
    std::memcpy(block.data() + sizeof(header), name.data(), name.size() * sizeof(wchar_t));
    ClipboardSession clipboard(owner);
    return clipboard.set(CF_HDROP, block.data(), block.size());
}

}  // namespace sk
