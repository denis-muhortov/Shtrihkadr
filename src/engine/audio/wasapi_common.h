#pragma once
// Внутреннее: общее для перечисления устройств и потоков захвата.
#include "../platform/win.h"  // раньше системных заголовков: NOMINMAX

#include <mmdeviceapi.h>

#include <string>

#include "../../core/base/text.h"
#include "audio_devices.h"

namespace sk {

inline HRESULT createDeviceEnumerator(winrt::com_ptr<IMMDeviceEnumerator>& enumerator) {
    return ::CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(enumerator.put()));
}

inline EDataFlow dataFlow(AudioFlow flow) { return flow == AudioFlow::Output ? eRender : eCapture; }

inline std::string endpointId(IMMDevice* device) {
    LPWSTR raw = nullptr;
    if (FAILED(device->GetId(&raw)) || raw == nullptr) return {};
    struct Free {
        LPWSTR text;
        ~Free() { ::CoTaskMemFree(text); }
    } owner{raw};
    return toUtf8(raw);
}

}  // namespace sk
