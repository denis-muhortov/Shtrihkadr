// Проверка мультимедийных компонентов Windows для установщика. На диске ничего не меняет.
// Перечень кодировщиков в реестре бывает заполнен и там, где они не работают, поэтому проверка
// записывает в память короткий MP4: чёрные кадры и тишину.
// Код выхода: 0 — всё есть; 10 — нет Media Foundation (Windows N); 11 — не работает кодировщик H.264;
// 12 — не работает кодировщик AAC; 13 — не создаётся MP4.
// SK_MEDIA_CHECK=<код> подменяет ответ: так проверяется поведение установщика на Windows N.
#include <windows.h>

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#include <wrl/client.h>

#include <cstdlib>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace {

enum ExitCode : int { kReady = 0, kNoMediaFoundation = 10, kNoH264 = 11, kNoAac = 12, kNoMp4 = 13 };

constexpr UINT32 kWidth = 640, kHeight = 480, kFps = 30, kRate = 48000;
constexpr LONGLONG kSecond = 10'000'000;
constexpr int kFrames = 10;

template <class F>
F function(HMODULE module, const char* name) {
    return module ? reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(module, name))) : nullptr;
}
HMODULE systemLibrary(const wchar_t* name) { return LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); }

using StreamFactory = HRESULT(STDAPICALLTYPE*)(IStream*, IMFByteStream**);

struct Api {
    HMODULE platform = systemLibrary(L"mfplat.dll");
    HMODULE writer = systemLibrary(L"mfreadwrite.dll");
    decltype(&MFStartup) startup = function<decltype(&MFStartup)>(platform, "MFStartup");
    decltype(&MFShutdown) shutdown = function<decltype(&MFShutdown)>(platform, "MFShutdown");
    decltype(&MFCreateAttributes) attributes = function<decltype(&MFCreateAttributes)>(platform, "MFCreateAttributes");
    decltype(&MFCreateMediaType) type = function<decltype(&MFCreateMediaType)>(platform, "MFCreateMediaType");
    decltype(&MFCreateSample) sample = function<decltype(&MFCreateSample)>(platform, "MFCreateSample");
    decltype(&MFCreateMemoryBuffer) buffer = function<decltype(&MFCreateMemoryBuffer)>(platform, "MFCreateMemoryBuffer");
    StreamFactory stream = function<StreamFactory>(platform, "MFCreateMFByteStreamOnStream");
    decltype(&MFCreateSinkWriterFromURL) sink =
        function<decltype(&MFCreateSinkWriterFromURL)>(writer, "MFCreateSinkWriterFromURL");

    bool complete() const {
        return startup && shutdown && attributes && type && sample && buffer && stream && sink;
    }
};

HRESULT videoType(const Api& api, const GUID& subtype, ComPtr<IMFMediaType>& type) {
    HRESULT hr = api.type(&type);
    if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_SUBTYPE, subtype);
    if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    if (SUCCEEDED(hr)) hr = type->SetUINT64(MF_MT_FRAME_SIZE, (UINT64{kWidth} << 32) | kHeight);
    if (SUCCEEDED(hr)) hr = type->SetUINT64(MF_MT_FRAME_RATE, (UINT64{kFps} << 32) | 1);
    if (SUCCEEDED(hr)) hr = type->SetUINT64(MF_MT_PIXEL_ASPECT_RATIO, (UINT64{1} << 32) | 1);
    return hr;
}

HRESULT audioType(const Api& api, const GUID& subtype, ComPtr<IMFMediaType>& type) {
    HRESULT hr = api.type(&type);
    if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_SUBTYPE, subtype);
    if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kRate);
    if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    return hr;
}

HRESULT addVideo(const Api& api, IMFSinkWriter* writer, DWORD& index) {
    ComPtr<IMFMediaType> output, input;
    HRESULT hr = videoType(api, MFVideoFormat_H264, output);
    if (SUCCEEDED(hr)) hr = output->SetUINT32(MF_MT_AVG_BITRATE, 1'000'000);
    if (SUCCEEDED(hr)) hr = writer->AddStream(output.Get(), &index);
    if (SUCCEEDED(hr)) hr = videoType(api, MFVideoFormat_NV12, input);
    if (SUCCEEDED(hr)) hr = writer->SetInputMediaType(index, input.Get(), nullptr);
    return hr;
}

HRESULT addAudio(const Api& api, IMFSinkWriter* writer, DWORD& index) {
    ComPtr<IMFMediaType> output, input;
    HRESULT hr = audioType(api, MFAudioFormat_AAC, output);
    if (SUCCEEDED(hr)) hr = output->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 16000);
    if (SUCCEEDED(hr)) hr = writer->AddStream(output.Get(), &index);
    if (SUCCEEDED(hr)) hr = audioType(api, MFAudioFormat_PCM, input);
    if (SUCCEEDED(hr)) hr = input->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
    if (SUCCEEDED(hr)) hr = input->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, kRate * 4);
    if (SUCCEEDED(hr)) hr = writer->SetInputMediaType(index, input.Get(), nullptr);
    return hr;
}

// Первые plain байт — нули, остальные — 128: для NV12 это чёрный кадр, для звука — тишина.
HRESULT write(const Api& api, IMFSinkWriter* writer, DWORD index, DWORD size, DWORD plain, int number) {
    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<IMFSample> sample;
    BYTE* bytes = nullptr;
    HRESULT hr = api.buffer(size, &buffer);
    if (SUCCEEDED(hr)) hr = buffer->Lock(&bytes, nullptr, nullptr);
    if (FAILED(hr)) return hr;
    std::memset(bytes, 0, plain);
    std::memset(bytes + plain, 128, size - plain);
    buffer->Unlock();
    hr = buffer->SetCurrentLength(size);
    if (SUCCEEDED(hr)) hr = api.sample(&sample);
    if (SUCCEEDED(hr)) hr = sample->AddBuffer(buffer.Get());
    if (SUCCEEDED(hr)) hr = sample->SetSampleTime(number * kSecond / kFps);
    if (SUCCEEDED(hr)) hr = sample->SetSampleDuration(kSecond / kFps);
    if (SUCCEEDED(hr)) hr = writer->WriteSample(index, sample.Get());
    return hr;
}

int record(const Api& api) {
    ComPtr<IStream> memory;
    ComPtr<IMFByteStream> stream;
    ComPtr<IMFAttributes> attributes;
    ComPtr<IMFSinkWriter> writer;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &memory)) || FAILED(api.stream(memory.Get(), &stream)) ||
        FAILED(api.attributes(&attributes, 1)) ||
        FAILED(attributes->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4)) ||
        FAILED(api.sink(nullptr, stream.Get(), attributes.Get(), &writer)))
        return kNoMp4;
    DWORD video = 0, audio = 0;
    if (FAILED(addVideo(api, writer.Get(), video))) return kNoH264;
    if (FAILED(addAudio(api, writer.Get(), audio))) return kNoAac;
    HRESULT hr = writer->BeginWriting();
    for (int i = 0; SUCCEEDED(hr) && i < kFrames; ++i) {
        hr = write(api, writer.Get(), video, kWidth * kHeight * 3 / 2, kWidth * kHeight, i);
        if (FAILED(hr)) return kNoH264;
        hr = write(api, writer.Get(), audio, kRate / kFps * 4, kRate / kFps * 4, i);
        if (FAILED(hr)) return kNoAac;
    }
    if (SUCCEEDED(hr)) hr = writer->Finalize();
    STATSTG info{};
    if (SUCCEEDED(hr)) hr = memory->Stat(&info, STATFLAG_NONAME);
    return SUCCEEDED(hr) && info.cbSize.QuadPart > 0 ? kReady : kNoMp4;
}

int check() {
    wchar_t forced[8]{};
    if (GetEnvironmentVariableW(L"SK_MEDIA_CHECK", forced, ARRAYSIZE(forced)) > 0) return _wtoi(forced);
    const Api api;
    if (!api.complete() || FAILED(api.startup(MF_VERSION, MFSTARTUP_LITE))) return kNoMediaFoundation;
    const int result = record(api);
    api.shutdown();
    return result;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return kNoMediaFoundation;
    const int result = check();
    CoUninitialize();
    return result;
}
