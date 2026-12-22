// Громкость и уровень звука устройства вывода по умолчанию.
#pragma once
#include "common.h"
#include <endpointvolume.h>
#include <mmdeviceapi.h>

class Audio {
public:
    Audio();
    ~Audio();
    void start(std::function<void()> changed);  // changed зовётся из чужого потока
    void stop();
    bool reopen();                              // после смены устройства вывода; true - устройство сменилось
    float volume();
    bool muted();
    void setVolume(float v);
    void setMuted(bool m);
    float peak();                               // 0..1, громкость звука прямо сейчас
private:
    struct Sink;
    ComPtr<IMMDeviceEnumerator> en_;
    ComPtr<IAudioEndpointVolume> vol_;
    ComPtr<IAudioMeterInformation> meter_;
    ComPtr<Sink> sink_;
    std::function<void()> changed_;
};
