#include "window_names.h"

#include <winver.h>

#include <cstdio>
#include <filesystem>
#include <vector>

namespace sk {
namespace {

std::wstring versionString(const std::vector<BYTE>& data, WORD language, WORD codePage) {
    wchar_t key[80]{};
    std::swprintf(key, 80, L"\\StringFileInfo\\%04x%04x\\FileDescription", language, codePage);
    void* value = nullptr;
    UINT length = 0;
    if (!::VerQueryValueW(data.data(), key, &value, &length) || value == nullptr || length == 0) return {};
    const auto* text = static_cast<const wchar_t*>(value);
    std::size_t size = 0;
    while (size < length && text[size] != L'\0') ++size;
    return std::wstring(text, size);
}

std::wstring fileDescription(const std::wstring& exePath) {
    DWORD unused = 0;
    const DWORD size = ::GetFileVersionInfoSizeW(exePath.c_str(), &unused);
    if (size == 0) return {};
    std::vector<BYTE> data(size);
    if (!::GetFileVersionInfoW(exePath.c_str(), 0, size, data.data())) return {};

    struct Translation {
        WORD language;
        WORD codePage;
    };
    void* value = nullptr;
    UINT length = 0;
    if (::VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", &value, &length) && value != nullptr) {
        const auto* items = static_cast<const Translation*>(value);
        for (std::size_t i = 0; i < length / sizeof(Translation); ++i) {
            std::wstring text = versionString(data, items[i].language, items[i].codePage);
            if (!text.empty()) return text;
        }
    }
    return versionString(data, 0x0409, 1200);
}

}  // namespace

std::wstring processImagePath(DWORD processId) {
    const Unique<EventTraits> process(::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId));
    if (!process) return {};
    std::wstring path(32'768, L'\0');
    auto size = static_cast<DWORD>(path.size());
    if (!::QueryFullProcessImageNameW(process.get(), 0, path.data(), &size)) return {};
    path.resize(size);
    return path;
}

std::wstring appDisplayName(const std::wstring& exePath) {
    if (exePath.empty()) return {};
    std::wstring name = fileDescription(exePath);
    if (!name.empty()) return name;
    return std::filesystem::path(exePath).stem().wstring();
}

}  // namespace sk
