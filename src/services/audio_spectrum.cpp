#include "services/audio_spectrum.h"
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <ks.h>
#include <ksmedia.h>
#include <complex>
#include <cstdint>
#include <cstring>
#include <numbers>

namespace dx {
namespace {
constexpr size_t sampleCount=1024;
constexpr DWORD sampleInterval=33;

enum class Encoding {unsupported, floating, pcm16, pcm24, pcm32};
Encoding encodingFor(const WAVEFORMATEX& format) {
    auto kind=format.wFormatTag;
    if(kind==WAVE_FORMAT_EXTENSIBLE&&format.cbSize>=sizeof(WAVEFORMATEXTENSIBLE)-sizeof(WAVEFORMATEX)){
        const auto& extended=reinterpret_cast<const WAVEFORMATEXTENSIBLE&>(format);
        if(extended.SubFormat==KSDATAFORMAT_SUBTYPE_IEEE_FLOAT)kind=WAVE_FORMAT_IEEE_FLOAT;
        if(extended.SubFormat==KSDATAFORMAT_SUBTYPE_PCM)kind=WAVE_FORMAT_PCM;
    }
    if(kind==WAVE_FORMAT_IEEE_FLOAT&&format.wBitsPerSample==32)return Encoding::floating;
    if(kind==WAVE_FORMAT_PCM){
        if(format.wBitsPerSample==16)return Encoding::pcm16;
        if(format.wBitsPerSample==24)return Encoding::pcm24;
        if(format.wBitsPerSample==32)return Encoding::pcm32;
    }
    return Encoding::unsupported;
}

float readSample(const BYTE* data,Encoding encoding) {
    switch(encoding){
    case Encoding::floating:{
        float sample{};
        std::memcpy(&sample,data,sizeof(sample));
        return std::isfinite(sample)?std::clamp(sample,-1.f,1.f):0.f;
    }
    case Encoding::pcm16:{
        int16_t sample{};
        std::memcpy(&sample,data,sizeof(sample));
        return sample/32768.f;
    }
    case Encoding::pcm24:{
        int sample=data[0]|(data[1]<<8)|(data[2]<<16);
        if(sample>=0x800000)sample-=0x1000000;
        return sample/8388608.f;
    }
    case Encoding::pcm32:{
        int32_t sample{};
        std::memcpy(&sample,data,sizeof(sample));
        return sample/2147483648.f;
    }
    default:return 0.f;
    }
}

struct SpectrumAnalyzer {
    std::array<float,sampleCount> samples{};
    size_t next{};

    void add(float sample) {
        samples[next]=sample;
        next=(next+1)%sampleCount;
    }

    std::array<float,3> bands(unsigned sampleRate) const {
        static const auto weights=[] {
            std::array<float,sampleCount> window{};
            for(size_t i=0;i<sampleCount;++i)
                window[i]=.5f-.5f*std::cos(2.f*std::numbers::pi_v<float>*i/(sampleCount-1));
            return window;
        }();
        std::array<std::complex<float>,sampleCount> transform{};
        // Load windowed samples into bit-reversed order for the in-place FFT.
        for(size_t i=0,reversed=0;i<sampleCount;++i){
            transform[reversed]=samples[(next+i)%sampleCount]*weights[i];
            size_t bit=sampleCount/2;
            while(bit&&(reversed&bit)){reversed^=bit;bit>>=1;}
            reversed^=bit;
        }
        for(size_t length=2;length<=sampleCount;length*=2){
            const auto rotation=std::polar(1.f,-2.f*std::numbers::pi_v<float>/length);
            for(size_t base=0;base<sampleCount;base+=length){
                std::complex<float> phase{1.f};
                for(size_t i=0;i<length/2;++i){
                    auto& low=transform[base+i];
                    auto& high=transform[base+i+length/2];
                    const auto product=high*phase;
                    high=low-product;
                    low+=product;
                    phase*=rotation;
                }
            }
        }
        std::array<float,3> energy{};
        for(size_t bin=1;bin<sampleCount/2;++bin){
            const auto frequency=bin*sampleRate/sampleCount;
            if(frequency<45||frequency>10000)continue;
            const size_t band=frequency<320?0:frequency<1800?1:2;
            energy[band]+=std::norm(transform[bin]);
        }
        for(auto& band:energy){
            const auto amplitude=std::sqrt(band)*(4.f/sampleCount);
            band=amplitude<.001f?0.f:std::clamp((20.f*std::log10(amplitude)+60.f)/54.f,0.f,1.f);
        }
        return energy;
    }
};

struct Capture {
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> audio;
    std::wstring deviceId;
    Encoding encoding{};
    unsigned rate{},stride{},channels{},bytesPerSample{};
    SpectrumAnalyzer analyzer;

    ~Capture(){close();}

    void close() {
        audio.Reset();
        if(started)client->Stop();
        started=false;
        client.Reset();
        deviceId.clear();
        analyzer={};
    }

    bool open(IMMDevice& device,std::wstring id) {
        close();
        if(FAILED(device.Activate(__uuidof(IAudioClient),CLSCTX_INPROC_SERVER,nullptr,
            reinterpret_cast<void**>(client.GetAddressOf()))))return false;
        WAVEFORMATEX* mix{};
        if(FAILED(client->GetMixFormat(&mix))){close();return false;}
        encoding=encodingFor(*mix);
        rate=mix->nSamplesPerSec;
        stride=mix->nBlockAlign;
        channels=mix->nChannels;
        bytesPerSample=mix->wBitsPerSample/8;
        const bool supported=encoding!=Encoding::unsupported&&rate&&channels&&stride>=channels*bytesPerSample;
        const auto initialized=supported?client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_LOOPBACK,
            1'000'000,0,mix,nullptr):E_INVALIDARG;
        CoTaskMemFree(mix);
        if(FAILED(initialized)||FAILED(client->GetService(IID_PPV_ARGS(&audio)))||FAILED(client->Start())){
            close();
            return false;
        }
        started=true;
        deviceId=std::move(id);
        return true;
    }

    bool read(bool& hasSamples) {
        for(;;){
            UINT32 available{};
            if(FAILED(audio->GetNextPacketSize(&available)))return false;
            if(!available)return true;
            BYTE* data{};
            UINT32 frames{};
            DWORD flags{};
            if(FAILED(audio->GetBuffer(&data,&frames,&flags,nullptr,nullptr)))return false;
            if(flags&AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)analyzer={};
            if(data&&!(flags&AUDCLNT_BUFFERFLAGS_SILENT)){
                for(UINT32 frame=0;frame<frames;++frame,data+=stride){
                    float mixed{};
                    for(unsigned channel=0;channel<channels;++channel)mixed+=readSample(data+channel*bytesPerSample,encoding);
                    analyzer.add(mixed/channels);
                }
                hasSamples=true;
            }else if(frames)analyzer={};
            if(FAILED(audio->ReleaseBuffer(frames)))return false;
        }
    }

private:
    bool started{};
};
}

AudioSpectrum::~AudioSpectrum() {
    if(worker_.joinable()){
        worker_.request_stop();
        SetEvent(wake_);
        worker_.join();
    }
    if(wake_)CloseHandle(wake_);
}

void AudioSpectrum::setEnabled(bool enabled) {
    if(enabled_.exchange(enabled)==enabled)return;
    if(!enabled)levels_=0;
    if(enabled&&!worker_.joinable()){
        if(!wake_)wake_=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(wake_)worker_=std::jthread([this](std::stop_token stop){read(stop);});
    }
    if(wake_)SetEvent(wake_);
}

SpectrumLevels AudioSpectrum::levels() const {
    auto packed=levels_.load();
    SpectrumLevels result{};
    for(auto& bar:result){bar=packed&15;packed>>=4;}
    return result;
}

void AudioSpectrum::read(std::stop_token stop) {
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return;
    {
        ComPtr<IMMDeviceEnumerator> devices;
        Capture capture;
        ULONGLONG nextDeviceCheck{};
        std::array<float,3> smoothed{};
        while(!stop.stop_requested()){
            if(!enabled_){
                capture.close();
                smoothed={};
                levels_=0;
                nextDeviceCheck=0;
                WaitForSingleObject(wake_,INFINITE);
                continue;
            }
            const auto now=ticks();
            if(now>=nextDeviceCheck){
                nextDeviceCheck=now+2000;
                if(!devices)CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&devices));
                ComPtr<IMMDevice> endpoint;
                LPWSTR id{};
                if(devices&&SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender,eMultimedia,&endpoint))&&SUCCEEDED(endpoint->GetId(&id))){
                    if(capture.deviceId!=id)capture.open(*endpoint.Get(),id);
                    CoTaskMemFree(id);
                }else capture.close();
            }
            bool hasSamples=false;
            if(capture.audio&&!capture.read(hasSamples)){capture.close();hasSamples=false;}
            const auto bands=hasSamples?capture.analyzer.bands(capture.rate):std::array<float,3>{};
            const std::array<float,3> target{.47f*bands[2],.73f*std::max(bands[0],bands[1]),
                *std::max_element(bands.begin(),bands.end())};
            for(size_t i=0;i<target.size();++i)
                smoothed[i]=std::lerp(smoothed[i],target[i],target[i]>smoothed[i]?.65f:.26f);
            const auto level=[&](size_t i){return static_cast<unsigned>(std::lround(15*smoothed[i]));};
            const auto middle=level(2),inner=std::min(middle,level(1)),outer=std::min(inner,level(0));
            if(enabled_)levels_=outer|(inner<<4)|(middle<<8)|(inner<<12)|(outer<<16);
            WaitForSingleObject(wake_,sampleInterval);
        }
    }
    CoUninitialize();
}
}
