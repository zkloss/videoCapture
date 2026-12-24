#include "ffaudioloopback.h"

#include "queue/ffaframequeue.h"
#include "filter/ffafilter.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <sstream>
#include <thread>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/channel_layout.h>
#include <libavutil/samplefmt.h>
}

namespace {
std::string hrError(const char* what, HRESULT hr)
{
    std::ostringstream oss;
    oss << what << " (0x" << std::hex << static_cast<unsigned long>(hr) << ")";
    return oss.str();
}
}

struct FFAudioLoopback::Impl {
    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    IAudioClient* client = nullptr;
    IAudioCaptureClient* capture = nullptr;
    int captureChannels = 2;
    int captureRate = FF_SAMPLE_RATE;
};

FFAudioLoopback::FFAudioLoopback()
{
}

FFAudioLoopback::~FFAudioLoopback()
{
    stop();
    close();
    wait();
}

bool FFAudioLoopback::isOpened() const
{
    return opened;
}

bool FFAudioLoopback::open(FFAFrameQueue* frameQueue)
{
    close();
    lastError.clear();
    if(!frameQueue){
        lastError = "audio frame queue is null";
        return false;
    }
    frmQueue = frameQueue;

    // 事件线程与采集线程都在 MTA 中使用 COM 接口
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if(FAILED(hr) && hr != RPC_E_CHANGED_MODE){
        lastError = hrError("CoInitializeEx failed", hr);
        frmQueue = nullptr;
        return false;
    }

    impl = new Impl();
    hr = CoCreateInstance(CLSID_MMDeviceEnumerator, nullptr, CLSCTX_ALL,
                          IID_IMMDeviceEnumerator, reinterpret_cast<void**>(&impl->enumerator));
    if(FAILED(hr) || !impl->enumerator){
        lastError = hrError("CoCreateInstance(MMDeviceEnumerator) failed", hr);
        close();
        return false;
    }

    hr = impl->enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &impl->device);
    if(FAILED(hr) || !impl->device){
        lastError = hrError("未找到可用的音频输出设备", hr);
        close();
        return false;
    }

    hr = impl->device->Activate(IID_IAudioClient, CLSCTX_ALL, nullptr,
                                reinterpret_cast<void**>(&impl->client));
    if(FAILED(hr) || !impl->client){
        lastError = hrError("Activate(IAudioClient) failed", hr);
        close();
        return false;
    }

    // 先尝试让音频引擎把共享模式混音格式自动转成 48kHz / 双声道 / 32bit float
    WAVEFORMATEX wfx = {};
    wfx.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    wfx.nChannels = 2;
    wfx.nSamplesPerSec = FF_SAMPLE_RATE;
    wfx.wBitsPerSample = 32;
    wfx.nBlockAlign = static_cast<WORD>(wfx.nChannels * wfx.wBitsPerSample / 8);
    wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;
    wfx.cbSize = 0;

    const DWORD wantedFlags = AUDCLNT_STREAMFLAGS_LOOPBACK
            | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
            | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    hr = impl->client->Initialize(AUDCLNT_SHAREMODE_SHARED, wantedFlags,
                                  10000000, 0, &wfx, nullptr);
    if(FAILED(hr)){
        // 个别系统不支持自动格式转换，退回系统混音格式（需为 48kHz 双声道 32bit float）
        WAVEFORMATEX* mix = nullptr;
        HRESULT mixHr = impl->client->GetMixFormat(&mix);
        if(SUCCEEDED(mixHr) && mix){
            impl->captureChannels = mix->nChannels;
            impl->captureRate = static_cast<int>(mix->nSamplesPerSec);
            const bool float32 = (mix->wBitsPerSample == 32);
            const bool formatOk = float32 && impl->captureChannels >= 1
                    && impl->captureRate == FF_SAMPLE_RATE;
            if(formatOk){
                hr = impl->client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                                              10000000, 0, mix, nullptr);
            }
            if(!formatOk){
                lastError = "当前系统混音格式不受支持（需要 48kHz 32bit float）";
                hr = E_FAIL;
            }
            CoTaskMemFree(mix);
        }
        else{
            lastError = hrError("GetMixFormat failed", mixHr);
            hr = mixHr;
        }
    }
    if(FAILED(hr)){
        if(lastError.empty()){
            lastError = hrError("IAudioClient::Initialize(loopback) failed", hr);
        }
        close();
        return false;
    }

    hr = impl->client->GetService(IID_IAudioCaptureClient,
                                  reinterpret_cast<void**>(&impl->capture));
    if(FAILED(hr) || !impl->capture){
        lastError = hrError("GetService(IAudioCaptureClient) failed", hr);
        close();
        return false;
    }

    hr = impl->client->Start();
    if(FAILED(hr)){
        lastError = hrError("IAudioClient::Start failed", hr);
        close();
        return false;
    }

    opened = true;
    return true;
}

void FFAudioLoopback::close()
{
    if(impl){
        if(impl->capture){
            impl->capture->Release();
            impl->capture = nullptr;
        }
        if(impl->client){
            impl->client->Stop();
            impl->client->Release();
            impl->client = nullptr;
        }
        if(impl->device){
            impl->device->Release();
            impl->device = nullptr;
        }
        if(impl->enumerator){
            impl->enumerator->Release();
            impl->enumerator = nullptr;
        }
        delete impl;
        impl = nullptr;
    }
    frmQueue = nullptr;
    opened = false;
}

void FFAudioLoopback::run()
{
    HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if(!impl || !impl->capture || !impl->client || !frmQueue){
        if(SUCCEEDED(comHr)){
            CoUninitialize();
        }
        return;
    }

    constexpr int frameSamples = 1024;
    constexpr size_t frameFloats = static_cast<size_t>(frameSamples) * 2;
    constexpr auto frameInterval = std::chrono::microseconds(1024LL * 1000000 / FF_SAMPLE_RATE);

    std::vector<float> pending;
    pending.reserve(static_cast<size_t>(FF_SAMPLE_RATE) * 2);
    auto nextEmit = std::chrono::steady_clock::now();

    while(!m_stop){
        // 1. 把 WASAPI 缓冲里已就绪的数据全部取到 pending
        UINT32 packetFrames = 0;
        HRESULT hr = impl->capture->GetNextPacketSize(&packetFrames);
        while(SUCCEEDED(hr) && packetFrames > 0 && !m_stop){
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            hr = impl->capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            if(FAILED(hr)){
                break;
            }
            if(frames > 0){
                const size_t oldSize = pending.size();
                pending.resize(oldSize + static_cast<size_t>(frames) * 2);
                if((flags & AUDCLNT_BUFFERFLAGS_SILENT) || data == nullptr){
                    std::fill(pending.begin() + static_cast<std::ptrdiff_t>(oldSize),
                              pending.end(), 0.0f);
                }
                else{
                    const float* src = reinterpret_cast<const float*>(data);
                    const int ch = std::max(1, impl->captureChannels);
                    for(UINT32 i = 0; i < frames; ++i){
                        const float* s = src + static_cast<size_t>(i) * static_cast<size_t>(ch);
                        const float l = s[0];
                        const float r = (ch > 1) ? s[1] : s[0];
                        pending[oldSize + static_cast<size_t>(i) * 2] = l;
                        pending[oldSize + static_cast<size_t>(i) * 2 + 1] = r;
                    }
                }
            }
            impl->capture->ReleaseBuffer(frames);
            hr = impl->capture->GetNextPacketSize(&packetFrames);
        }

        // 2. 按真实时间节奏每 21.33ms 输出一帧，无声音时补静音，保证音频流连续
        const auto now = std::chrono::steady_clock::now();
        if(now >= nextEmit){
            int emitted = 0;
            while(now >= nextEmit && !m_stop && emitted < 4){
                AVFrame* frame = av_frame_alloc();
                if(!frame){
                    break;
                }
                frame->format = FF_SAMPLE_FMT;
                frame->sample_rate = FF_SAMPLE_RATE;
                frame->nb_samples = frameSamples;
                av_channel_layout_default(&frame->ch_layout, 2);
                if(av_frame_get_buffer(frame, 0) < 0){
                    av_frame_free(&frame);
                    break;
                }
                const int got = std::min<int>(frameSamples,
                                              static_cast<int>(pending.size() / 2));
                for(int ch = 0; ch < 2; ++ch){
                    float* dst = reinterpret_cast<float*>(frame->data[ch]);
                    for(int i = 0; i < got; ++i){
                        dst[i] = pending[static_cast<size_t>(i) * 2 + static_cast<size_t>(ch)];
                    }
                    if(got < frameSamples){
                        std::memset(dst + got, 0,
                                    static_cast<size_t>(frameSamples - got) * sizeof(float));
                    }
                }
                if(got > 0){
                    pending.erase(pending.begin(), pending.begin() + got * 2);
                }
                frmQueue->enqueue(frame);
                av_frame_free(&frame);

                nextEmit += frameInterval;
                ++emitted;
                if(now - nextEmit > std::chrono::milliseconds(200)){
                    nextEmit = now; // 落后太多时重新对齐，避免爆输出帧
                }
            }
        }
        else{
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }

        // 避免异常情况下缓冲无限增长（只保留最近 1 秒）
        const size_t maxPending = static_cast<size_t>(FF_SAMPLE_RATE) * 2;
        if(pending.size() > maxPending){
            pending.erase(pending.begin(),
                          pending.begin() + static_cast<std::ptrdiff_t>(pending.size() - maxPending));
        }
    }

    if(SUCCEEDED(comHr)){
        CoUninitialize();
    }
}
