#include "audio_devices.h"

#include <propidl.h>
#include <propsys.h>

#include <mutex>

#include "../platform/registry.h"
#include "wasapi_common.h"

namespace sk {
namespace {

// PKEY_Device_FriendlyName: объявляем сами, чтобы не тянуть INITGUID в модуль.
constexpr PROPERTYKEY kFriendlyName{
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};

std::wstring friendlyName(IMMDevice* device) {
    winrt::com_ptr<IPropertyStore> store;
    if (FAILED(device->OpenPropertyStore(STGM_READ, store.put()))) return {};
    PROPVARIANT value;
    ::PropVariantInit(&value);
    std::wstring name;
    if (SUCCEEDED(store->GetValue(kFriendlyName, &value)) && value.vt == VT_LPWSTR && value.pwszVal != nullptr) {
        name = value.pwszVal;
    }
    ::PropVariantClear(&value);
    return name;
}

// Методы приходят из потоков службы звука и ничего не ждут: только передают сигнал дальше.
class NotificationClient : public winrt::implements<NotificationClient, IMMNotificationClient> {
public:
    explicit NotificationClient(std::function<void()> changed) : changed_(std::move(changed)) {}

    // После возврата callback больше не вызывается, даже если уведомление было в пути.
    void disable() noexcept {
        const std::lock_guard lock(mutex_);
        changed_ = nullptr;
    }

    HRESULT __stdcall OnDeviceStateChanged(LPCWSTR, DWORD) noexcept override { return notify(); }
    HRESULT __stdcall OnDeviceAdded(LPCWSTR) noexcept override { return notify(); }
    HRESULT __stdcall OnDeviceRemoved(LPCWSTR) noexcept override { return notify(); }
    HRESULT __stdcall OnDefaultDeviceChanged(EDataFlow, ERole role, LPCWSTR) noexcept override {
        return role == eConsole ? notify() : S_OK;
    }
    // Свойства меняются часто и на список устройств почти не влияют.
    HRESULT __stdcall OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) noexcept override { return S_OK; }

private:
    HRESULT notify() noexcept {
        try {
            const std::lock_guard lock(mutex_);
            if (changed_) changed_();
        } catch (...) {
            return E_FAIL;
        }
        return S_OK;
    }

    std::mutex mutex_;
    std::function<void()> changed_;
};

// Ссылка на MTA не привязана к потоку, в отличие от CoInitializeEx: наблюдатель можно
// удалить не там, где он создан.
class MtaUsage {
public:
    MtaUsage() {
        if (FAILED(::CoIncrementMTAUsage(&cookie_))) cookie_ = nullptr;
    }
    ~MtaUsage() {
        if (cookie_ != nullptr) ::CoDecrementMTAUsage(cookie_);
    }
    MtaUsage(const MtaUsage&) = delete;
    MtaUsage& operator=(const MtaUsage&) = delete;

private:
    CO_MTA_USAGE_COOKIE cookie_ = nullptr;
};

class Watcher final : public AudioDeviceWatcher {
public:
    bool start(std::function<void()> changed) {
        if (FAILED(createDeviceEnumerator(enumerator_))) return false;
        client_ = winrt::make_self<NotificationClient>(std::move(changed));
        if (FAILED(enumerator_->RegisterEndpointNotificationCallback(client_.get()))) {
            client_ = nullptr;
            return false;
        }
        return true;
    }
    ~Watcher() override {
        if (!client_) return;
        client_->disable();
        enumerator_->UnregisterEndpointNotificationCallback(client_.get());
    }

private:
    MtaUsage apartment_;  // объявлен первым: освобождается после интерфейсов
    winrt::com_ptr<IMMDeviceEnumerator> enumerator_;
    winrt::com_ptr<NotificationClient> client_;
};

bool consentIs(HKEY root, const wchar_t* subKey, const wchar_t* expected) {
    const auto value = registryString(root, subKey, L"Value");
    return value && ::lstrcmpiW(value->c_str(), expected) == 0;
}

}  // namespace

std::vector<AudioDevice> audioDevices(AudioFlow flow) {
    std::vector<AudioDevice> result;
    const ComScope com;
    try {
        winrt::com_ptr<IMMDeviceEnumerator> enumerator;
        if (FAILED(createDeviceEnumerator(enumerator))) return result;

        std::string defaultId;
        winrt::com_ptr<IMMDevice> preferred;
        if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(dataFlow(flow), eConsole, preferred.put()))) {
            defaultId = endpointId(preferred.get());
        }
        winrt::com_ptr<IMMDeviceCollection> devices;
        if (FAILED(enumerator->EnumAudioEndpoints(dataFlow(flow), DEVICE_STATE_ACTIVE, devices.put()))) return result;
        UINT count = 0;
        if (FAILED(devices->GetCount(&count))) return result;
        for (UINT i = 0; i < count; ++i) {
            winrt::com_ptr<IMMDevice> device;
            if (FAILED(devices->Item(i, device.put()))) continue;
            AudioDevice info;
            info.id = endpointId(device.get());
            if (info.id.empty()) continue;
            info.name = friendlyName(device.get());
            info.isDefault = info.id == defaultId;
            result.push_back(std::move(info));
        }
    } catch (...) {
        result.clear();
    }
    return result;
}

std::string defaultAudioDevice(AudioFlow flow) {
    const ComScope com;
    try {
        winrt::com_ptr<IMMDeviceEnumerator> enumerator;
        winrt::com_ptr<IMMDevice> device;
        if (FAILED(createDeviceEnumerator(enumerator)) ||
            FAILED(enumerator->GetDefaultAudioEndpoint(dataFlow(flow), eConsole, device.put()))) {
            return {};
        }
        return endpointId(device.get());
    } catch (...) {
        return {};
    }
}

std::unique_ptr<AudioDeviceWatcher> AudioDeviceWatcher::create(std::function<void()> changed) {
    try {
        auto watcher = std::make_unique<Watcher>();
        if (!watcher->start(std::move(changed))) return nullptr;
        return watcher;
    } catch (...) {
        return nullptr;
    }
}

// Недокументированные ключи согласия — только подсказка; решает HRESULT при открытии устройства.
MicrophoneAccess microphoneAccess() {
    constexpr const wchar_t* kStore =
        L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\microphone";
    constexpr const wchar_t* kDesktop =
        L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\microphone\\NonPackaged";
    if (consentIs(HKEY_LOCAL_MACHINE, kStore, L"Deny") || consentIs(HKEY_CURRENT_USER, kStore, L"Deny") ||
        consentIs(HKEY_CURRENT_USER, kDesktop, L"Deny")) {
        return MicrophoneAccess::Denied;
    }
    return consentIs(HKEY_CURRENT_USER, kStore, L"Allow") ? MicrophoneAccess::Allowed : MicrophoneAccess::Unknown;
}

}  // namespace sk
