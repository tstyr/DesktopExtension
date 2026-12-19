#include "services/audio_endpoint.h"
#include "core/common.h"
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>

namespace dx {
namespace {
HRESULT audioEnumerator(ComPtr<IMMDeviceEnumerator>& enumerator) {
    return CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&enumerator));
}
}
HRESULT defaultVolume(float& volume, bool& muted, const float* setVolume, const bool* setMute) {
    ComPtr<IMMDeviceEnumerator> enumerator; ComPtr<IMMDevice> device; ComPtr<IAudioEndpointVolume> endpoint;
    HRESULT hr = audioEnumerator(enumerator);
    if (FAILED(hr) ||
        FAILED(hr = enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device)) ||
        FAILED(hr = device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
            reinterpret_cast<void**>(endpoint.GetAddressOf())))) return hr;
    if (setVolume && FAILED(hr = endpoint->SetMasterVolumeLevelScalar(*setVolume, nullptr))) return hr;
    if (setMute && FAILED(hr = endpoint->SetMute(*setMute, nullptr))) return hr;
    BOOL mute{};
    if (SUCCEEDED(hr = endpoint->GetMasterVolumeLevelScalar(&volume))) hr = endpoint->GetMute(&mute);
    muted = mute != FALSE;
    return hr;
}
std::wstring outputDevices() {
    ComPtr<IMMDeviceEnumerator> enumerator; ComPtr<IMMDeviceCollection> devices; ComPtr<IMMDevice> current;
    if (FAILED(audioEnumerator(enumerator)) || FAILED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices)))
        return L"出力デバイスを取得できません";
    LPWSTR currentId{};
    if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &current))) current->GetId(&currentId);
    UINT count{}; devices->GetCount(&count);
    std::wstring output;
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device; ComPtr<IPropertyStore> props;
        if (FAILED(devices->Item(i, &device)) || FAILED(device->OpenPropertyStore(STGM_READ, &props))) continue;
        PROPVARIANT value{}; LPWSTR id{}; device->GetId(&id);
        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR) {
            output += value.pwszVal;
            if (id && currentId && equal(id, currentId)) output += L" （既定）";
            output += L"\r\n";
        }
        PropVariantClear(&value); CoTaskMemFree(id);
    }
    CoTaskMemFree(currentId);
    return output.empty() ? L"有効な音声出力がありません" : output;
}
}
