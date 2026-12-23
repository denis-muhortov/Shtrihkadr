// Проверка мультимедийных компонентов Windows для установщика. Ничего не выводит и не меняет.
// Код выхода: 0 — всё есть; 10 — нет Media Foundation (Windows N); 11 — нет кодировщика H.264;
// 12 — нет кодировщика AAC; 13 — нет компонента записи MP4.
#include <windows.h>

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mftransform.h>

namespace {

enum ExitCode : int { kReady = 0, kNoMediaFoundation = 10, kNoH264 = 11, kNoAac = 12, kNoMp4 = 13 };

template <class F>
F function(HMODULE module, const char* name) {
    return module ? reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(module, name))) : nullptr;
}

HMODULE systemLibrary(const wchar_t* name) { return LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); }

bool hasEncoder(decltype(&MFTEnumEx) enumerate, const GUID& category, const GUID& major, const GUID& subtype) {
    const MFT_REGISTER_TYPE_INFO output{major, subtype};
    IMFActivate** found = nullptr;
    UINT32 count = 0;
    const HRESULT hr = enumerate(category, MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_ASYNCMFT | MFT_ENUM_FLAG_HARDWARE,
                                 nullptr, &output, &found, &count);
    for (UINT32 i = 0; SUCCEEDED(hr) && i < count; ++i) found[i]->Release();
    CoTaskMemFree(found);
    return SUCCEEDED(hr) && count > 0;
}

int check() {
    const HMODULE platform = systemLibrary(L"mfplat.dll");
    const auto startup = function<decltype(&MFStartup)>(platform, "MFStartup");
    const auto shutdown = function<decltype(&MFShutdown)>(platform, "MFShutdown");
    const auto enumerate = function<decltype(&MFTEnumEx)>(platform, "MFTEnumEx");
    if (!startup || !shutdown || !enumerate || FAILED(startup(MF_VERSION, MFSTARTUP_LITE))) return kNoMediaFoundation;

    int result = kReady;
    if (!hasEncoder(enumerate, MFT_CATEGORY_VIDEO_ENCODER, MFMediaType_Video, MFVideoFormat_H264)) result = kNoH264;
    else if (!hasEncoder(enumerate, MFT_CATEGORY_AUDIO_ENCODER, MFMediaType_Audio, MFAudioFormat_AAC)) result = kNoAac;
    else if (!function<decltype(&MFCreateSinkWriterFromURL)>(systemLibrary(L"mfreadwrite.dll"), "MFCreateSinkWriterFromURL")) result = kNoMp4;
    shutdown();
    return result;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return kNoMediaFoundation;
    const int result = check();
    CoUninitialize();
    return result;
}
