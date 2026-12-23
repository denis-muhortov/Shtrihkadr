#include "dialogs.h"

#include <shobjidl.h>
#include <unknwn.h>
#include <winrt/base.h>

namespace sk {
namespace {

std::optional<std::filesystem::path> run(IFileDialog* dialog, HWND owner, const std::filesystem::path& start) {
    std::error_code ec;
    if (!start.empty() && std::filesystem::exists(start, ec)) {
        winrt::com_ptr<IShellItem> folder;
        if (SUCCEEDED(SHCreateItemFromParsingName(start.c_str(), nullptr, IID_PPV_ARGS(folder.put()))))
            dialog->SetFolder(folder.get());
    }
    if (FAILED(dialog->Show(owner))) return std::nullopt;
    winrt::com_ptr<IShellItem> item;
    if (FAILED(dialog->GetResult(item.put()))) return std::nullopt;
    PWSTR raw = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &raw))) return std::nullopt;
    std::filesystem::path path(raw);
    CoTaskMemFree(raw);
    return path;
}

}  // namespace

std::optional<std::filesystem::path> pickFolder(HWND owner, const std::filesystem::path& start) {
    winrt::com_ptr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.put()))))
        return std::nullopt;
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dialog->SetTitle(L"Папка для сохранения");
    dialog->SetOkButtonLabel(L"Выбрать");
    return run(dialog.get(), owner, start);
}

std::optional<std::filesystem::path> pickFile(HWND owner, FilePick kind, const std::filesystem::path& start) {
    winrt::com_ptr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.put()))))
        return std::nullopt;
    const COMDLG_FILTERSPEC video{L"Видео MP4", L"*.mp4"};
    const COMDLG_FILTERSPEC shot{L"Снимок PNG", L"*.png"};
    dialog->SetFileTypes(1, kind == FilePick::Video ? &video : &shot);
    dialog->SetTitle(L"Где теперь этот файл");
    return run(dialog.get(), owner, start);
}

std::optional<std::filesystem::path> pickReportPath(HWND owner) {
    winrt::com_ptr<IFileSaveDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.put()))))
        return std::nullopt;
    const COMDLG_FILTERSPEC text{L"Текстовый файл", L"*.txt"};
    dialog->SetFileTypes(1, &text);
    dialog->SetDefaultExtension(L"txt");
    dialog->SetFileName(L"Диагностика Штрихкадра.txt");
    return run(dialog.get(), owner, {});
}

}  // namespace sk
