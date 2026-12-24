#pragma once
// Внутренние помощники модуля encode. Наружу не подключается.
#include "media_types.h"  // первым: настройки windows.h из platform/win.h

#include <combaseapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfobjects.h>
#include <mfreadwrite.h>  // только после mfidl.h
#include <mftransform.h>

#include <cstdint>
#include <exception>
#include <vector>

#include "../../core/base/time.h"
#include "../platform/file_io.h"

namespace sk {

// Держит MTA процесса: объект Media Foundation может быть разрушен не в том потоке, где создан,
// поэтому пара CoInitialize/CoUninitialize здесь не годится.
class MtaRef {
public:
    MtaRef() {
        if (FAILED(::CoIncrementMTAUsage(&cookie_))) cookie_ = {};
    }
    ~MtaRef() {
        if (cookie_) ::CoDecrementMTAUsage(cookie_);
    }
    MtaRef(const MtaRef&) = delete;
    MtaRef& operator=(const MtaRef&) = delete;

private:
    CO_MTA_USAGE_COOKIE cookie_{};
};

// Общее окружение: MTA живёт дольше, чем Media Foundation.
struct MfEnv {
    MtaRef mta;
    MediaFoundationScope media;
    const Error& error() const { return media.error(); }
};

// Пока объект жив, рабочие очереди Media Foundation идут с приоритетом захвата: запись и сборка MP4 — это
// сотни коротких заданий, и под нагрузкой каждое ждало бы своей очереди. Создавать при запущенной Media Foundation.
class MfPriority {
public:
    MfPriority();
    ~MfPriority();
    MfPriority(const MfPriority&) = delete;
    MfPriority& operator=(const MfPriority&) = delete;
};

// code — общее название сбоя. Если Windows назвала причину сама (нет места, нет доступа, диск пропал), вернее она.
inline Error mfError(ErrorCode code, HRESULT hr) {
    if (HRESULT_FACILITY(hr) == FACILITY_WIN32) {
        const ErrorCode known = fileError(static_cast<DWORD>(HRESULT_CODE(hr))).code;
        if (known != ErrorCode::FileFailed) code = known;
    }
    return hrError(code, hr);
}
inline Error check(ErrorCode code, HRESULT hr) { return FAILED(hr) ? mfError(code, hr) : Error{}; }

// Граница модуля: исключения (bad_alloc, hresult_error, ошибки filesystem) превращаются в Error.
template <class F>
auto guarded(ErrorCode code, F&& body) -> decltype(body()) {
    try {
        return body();
    } catch (const winrt::hresult_error& e) {
        return Error{code, static_cast<std::int32_t>(e.code().value)};
    } catch (const std::exception&) {
        return Error{code, static_cast<std::int32_t>(E_FAIL)};
    }
}

// Запоминает первый отказ в цепочке установки атрибутов.
struct HrChain {
    HRESULT hr = S_OK;
    void operator()(HRESULT next) {
        if (SUCCEEDED(hr)) hr = next;
    }
};

class BufferLock {
public:
    explicit BufferLock(IMFMediaBuffer* buffer) : buffer_(buffer) {
        hr_ = buffer_->Lock(&data_, nullptr, &length_);
    }
    ~BufferLock() {
        if (SUCCEEDED(hr_)) buffer_->Unlock();
    }
    BufferLock(const BufferLock&) = delete;
    BufferLock& operator=(const BufferLock&) = delete;
    HRESULT result() const { return hr_; }
    BYTE* data() const { return data_; }
    DWORD length() const { return length_; }

private:
    IMFMediaBuffer* buffer_;
    BYTE* data_ = nullptr;
    DWORD length_ = 0;
    HRESULT hr_ = E_FAIL;
};

HRESULT makeSample(DWORD capacity, winrt::com_ptr<IMFSample>& sample, winrt::com_ptr<IMFMediaBuffer>& buffer);
// Сэмпл с копией данных и метками времени.
HRESULT makeSample(const std::uint8_t* data, std::size_t size, Ticks time, Ticks duration,
                   winrt::com_ptr<IMFSample>& sample);
HRESULT sampleBytes(IMFSample* sample, std::vector<std::uint8_t>& out);
std::vector<std::uint8_t> blobAttribute(IMFAttributes* attributes, REFGUID key);

// Один вызов ProcessOutput. S_OK без сэмпла возможен; MF_E_TRANSFORM_NEED_MORE_INPUT и
// MF_E_TRANSFORM_STREAM_CHANGE возвращаются как есть.
HRESULT processOutput(IMFTransform* mft, DWORD stream, DWORD minBytes, winrt::com_ptr<IMFSample>& out);
// После смены формата принять первый предложенный тип нужного подтипа (GUID_NULL — любой).
HRESULT renegotiateOutput(IMFTransform* mft, DWORD stream, REFGUID subtype);

}  // namespace sk
