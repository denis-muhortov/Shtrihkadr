#include "mf_util.h"

#include <algorithm>
#include <cstring>

namespace sk {

HRESULT makeSample(DWORD capacity, winrt::com_ptr<IMFSample>& sample, winrt::com_ptr<IMFMediaBuffer>& buffer) {
    sample = nullptr;
    buffer = nullptr;
    HRESULT hr = ::MFCreateSample(sample.put());
    if (SUCCEEDED(hr)) hr = ::MFCreateMemoryBuffer(capacity, buffer.put());
    if (SUCCEEDED(hr)) hr = sample->AddBuffer(buffer.get());
    return hr;
}

HRESULT makeSample(const std::uint8_t* data, std::size_t size, Ticks time, Ticks duration,
                   winrt::com_ptr<IMFSample>& sample) {
    if (size > MAXDWORD) return E_INVALIDARG;
    winrt::com_ptr<IMFMediaBuffer> buffer;
    HRESULT hr = makeSample(static_cast<DWORD>(size), sample, buffer);
    if (FAILED(hr)) return hr;
    {
        BufferLock lock(buffer.get());
        if (FAILED(lock.result())) return lock.result();
        if (size) std::memcpy(lock.data(), data, size);
    }
    HrChain chain;
    chain(buffer->SetCurrentLength(static_cast<DWORD>(size)));
    chain(sample->SetSampleTime(time));
    chain(sample->SetSampleDuration(duration));
    return chain.hr;
}

HRESULT sampleBytes(IMFSample* sample, std::vector<std::uint8_t>& out) {
    winrt::com_ptr<IMFMediaBuffer> buffer;
    const HRESULT hr = sample->ConvertToContiguousBuffer(buffer.put());
    if (FAILED(hr)) return hr;
    BufferLock lock(buffer.get());
    if (FAILED(lock.result())) return lock.result();
    out.assign(lock.data(), lock.data() + lock.length());
    return S_OK;
}

std::vector<std::uint8_t> blobAttribute(IMFAttributes* attributes, REFGUID key) {
    std::vector<std::uint8_t> blob;
    UINT32 size = 0;
    if (FAILED(attributes->GetBlobSize(key, &size)) || size == 0) return blob;
    blob.resize(size);
    if (FAILED(attributes->GetBlob(key, blob.data(), size, nullptr))) blob.clear();
    return blob;
}

HRESULT processOutput(IMFTransform* mft, DWORD stream, DWORD minBytes, winrt::com_ptr<IMFSample>& out) {
    out = nullptr;
    MFT_OUTPUT_STREAM_INFO info{};
    HRESULT hr = mft->GetOutputStreamInfo(stream, &info);
    if (FAILED(hr)) return hr;

    const bool provided =
        (info.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) != 0;
    winrt::com_ptr<IMFSample> own;
    if (!provided) {
        winrt::com_ptr<IMFMediaBuffer> buffer;
        const DWORD size = (std::max)(info.cbSize, minBytes);
        hr = ::MFCreateSample(own.put());
        if (SUCCEEDED(hr)) {
            hr = info.cbAlignment > 1 ? ::MFCreateAlignedMemoryBuffer(size, info.cbAlignment - 1, buffer.put())
                                      : ::MFCreateMemoryBuffer(size, buffer.put());
        }
        if (SUCCEEDED(hr)) hr = own->AddBuffer(buffer.get());
        if (FAILED(hr)) return hr;
    }

    MFT_OUTPUT_DATA_BUFFER data{};
    data.dwStreamID = stream;
    data.pSample = own.get();
    DWORD status = 0;
    hr = mft->ProcessOutput(0, 1, &data, &status);
    if (data.pEvents) data.pEvents->Release();
    if (provided && data.pSample) {
        out.attach(data.pSample);
    } else if (SUCCEEDED(hr)) {
        out = std::move(own);
    }
    if (FAILED(hr)) out = nullptr;
    if (SUCCEEDED(hr) && (data.dwStatus & MFT_OUTPUT_DATA_BUFFER_NO_SAMPLE)) out = nullptr;
    return hr;
}

HRESULT renegotiateOutput(IMFTransform* mft, DWORD stream, REFGUID subtype) {
    for (DWORD i = 0; i < 64; ++i) {
        winrt::com_ptr<IMFMediaType> type;
        const HRESULT hr = mft->GetOutputAvailableType(stream, i, type.put());
        if (FAILED(hr)) return hr;
        GUID offered{};
        if (subtype != GUID_NULL && (FAILED(type->GetGUID(MF_MT_SUBTYPE, &offered)) || offered != subtype)) {
            continue;
        }
        return mft->SetOutputType(stream, type.get(), 0);
    }
    return MF_E_INVALIDMEDIATYPE;
}

}  // namespace sk
