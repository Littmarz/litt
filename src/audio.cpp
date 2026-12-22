#include "audio.h"
#include <atomic>
#include <wrl/implements.h>

struct Audio::Sink : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                                  IAudioEndpointVolumeCallback, IMMNotificationClient> {
    std::function<void()> fn;
    STDMETHODIMP OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA) override { fn(); return S_OK; }
    STDMETHODIMP OnDefaultDeviceChanged(EDataFlow f, ERole r, LPCWSTR) override {
        if (f == eRender && r == eMultimedia) { deviceChanged = true; fn(); }
        return S_OK;
    }
    STDMETHODIMP OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
    STDMETHODIMP OnDeviceAdded(LPCWSTR) override { return S_OK; }
    STDMETHODIMP OnDeviceRemoved(LPCWSTR) override { return S_OK; }
    STDMETHODIMP OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }
    std::atomic<bool> deviceChanged{false};
};

void Audio::start(std::function<void()> changed) {
    stop();
    changed_ = std::move(changed);
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en_)))) return;
    sink_ = Microsoft::WRL::Make<Sink>();
    sink_->fn = changed_;
    en_->RegisterEndpointNotificationCallback(sink_.Get());
    sink_->deviceChanged = true;
    reopen();
}

bool Audio::reopen() {
    if (!en_ || !sink_->deviceChanged.exchange(false)) return false;
    if (vol_) vol_->UnregisterControlChangeNotify(sink_.Get());
    vol_.Reset(); meter_.Reset();
    ComPtr<IMMDevice> d;
    if (FAILED(en_->GetDefaultAudioEndpoint(eRender, eMultimedia, &d))) return true;
    d->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**)vol_.GetAddressOf());
    d->Activate(__uuidof(IAudioMeterInformation), CLSCTX_ALL, nullptr, (void**)meter_.GetAddressOf());
    if (vol_) vol_->RegisterControlChangeNotify(sink_.Get());
    return true;
}

void Audio::stop() {
    if (vol_) vol_->UnregisterControlChangeNotify(sink_.Get());
    if (en_ && sink_) en_->UnregisterEndpointNotificationCallback(sink_.Get());
    vol_.Reset(); meter_.Reset(); en_.Reset(); sink_.Reset();
}

float Audio::volume() { float v = 0; if (vol_) vol_->GetMasterVolumeLevelScalar(&v); return v; }
bool Audio::muted() { BOOL m = FALSE; if (vol_) vol_->GetMute(&m); return m; }
void Audio::setVolume(float v) { if (vol_) vol_->SetMasterVolumeLevelScalar(clamp01(v), nullptr); }
void Audio::setMuted(bool m) { if (vol_) vol_->SetMute(m, nullptr); }
float Audio::peak() { float p = 0; if (meter_) meter_->GetPeakValue(&p); return p; }
Audio::Audio() = default;
Audio::~Audio() { stop(); }
