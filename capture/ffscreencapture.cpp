#include "ffscreencapture.h"
#include "queue/ffvframequeue.h"
#include <chrono>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>

extern "C" {
#include <libavutil/error.h>
#include <libavutil/frame.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

namespace {
std::string errText(int err)
{
    char buf[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(err, buf, sizeof(buf));
    return std::string(buf);
}

template <typename T>
void safeRelease(T*& p)
{
    if(p){
        p->Release();
        p = nullptr;
    }
}

// 将 Desktop Duplication 提供的鼠标指针形状绘制到 BGRA 桌面帧上
void drawCursor(uint8_t* base, int pitch, int screenW, int screenH,
                const std::vector<uint8_t>& shape, const DXGI_OUTDUPL_POINTER_SHAPE_INFO& pi,
                POINT pos)
{
    int sw = static_cast<int>(pi.Width);
    int sh = static_cast<int>(pi.Height);
    if(sw <= 0 || sh <= 0 || shape.empty()){
        return;
    }
    const int sp = static_cast<int>(pi.Pitch);
    if(pi.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MONOCHROME){
        if(sp <= 0){
            return;
        }
        // 单色指针是「AND 掩码 + XOR 掩码」两块等高的 1bpp 位图。
        // 多数驱动 Height 只报单块高度，个别驱动会把 Height 报成两块总高度，
        // 这里按缓冲区实际行数校正，否则会把 XOR 掩码当成 AND 掩码画出整块黑框（如 I 形文本光标）。
        const size_t rows = shape.size() / static_cast<size_t>(sp);
        if(rows >= static_cast<size_t>(sh) * 2){
            // 正常：Height 为单块高度
        }
        else if(rows >= 2){
            sh = static_cast<int>(rows / 2);
        }
        else{
            return;
        }
        if(shape.size() < static_cast<size_t>(sh) * 2 * static_cast<size_t>(sp)){
            return;
        }
    }
    const int left = pos.x - static_cast<int>(pi.HotSpot.x);
    const int top = pos.y - static_cast<int>(pi.HotSpot.y);
    const int x0 = std::max(0, -left);
    const int x1 = std::min(sw, screenW - left);
    const int y0 = std::max(0, -top);
    const int y1 = std::min(sh, screenH - top);
    if(x0 >= x1 || y0 >= y1){
        return;
    }

    if(pi.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MONOCHROME){
        const size_t xorOffset = static_cast<size_t>(sh) * static_cast<size_t>(sp);
        for(int y = y0; y < y1; ++y){
            const uint8_t* andRow = shape.data() + static_cast<size_t>(y) * sp;
            const uint8_t* xorRow = shape.data() + xorOffset + static_cast<size_t>(y) * sp;
            uint8_t* dst = base + static_cast<size_t>(top + y) * pitch + static_cast<size_t>(left) * 4;
            for(int x = x0; x < x1; ++x){
                const uint8_t bit = static_cast<uint8_t>(0x80 >> (x & 7));
                const bool andSet = (andRow[x >> 3] & bit) != 0;
                const bool xorSet = (xorRow[x >> 3] & bit) != 0;
                uint8_t* p = dst + static_cast<size_t>(x) * 4;
                if(andSet){
                    if(xorSet){
                        p[0] = static_cast<uint8_t>(255 - p[0]);
                        p[1] = static_cast<uint8_t>(255 - p[1]);
                        p[2] = static_cast<uint8_t>(255 - p[2]);
                    }
                }
                else{
                    const uint8_t v = xorSet ? 255 : 0;
                    p[0] = v; p[1] = v; p[2] = v;
                }
            }
        }
    }
    else if(pi.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_COLOR
            || pi.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MASKED_COLOR){
        for(int y = y0; y < y1; ++y){
            const uint8_t* srcRow = shape.data() + static_cast<size_t>(y) * sp;
            uint8_t* dstRow = base + static_cast<size_t>(top + y) * pitch + static_cast<size_t>(left) * 4;
            for(int x = x0; x < x1; ++x){
                const uint8_t* s = srcRow + static_cast<size_t>(x) * 4;
                uint8_t* d = dstRow + static_cast<size_t>(x) * 4;
                const uint8_t a = s[3];
                if(pi.Type == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MASKED_COLOR){
                    // DXGI 规范：alpha=0x00 时用 RGB 覆盖屏幕，alpha=0xFF 时与屏幕做 XOR。
                    // 系统 I 形文本光标等单色光标常以白色 XOR 像素表示，反过来会把整块透明区画成黑框。
                    if(a == 0x00){
                        d[0] = s[0]; d[1] = s[1]; d[2] = s[2];
                    }
                    else if(a == 0xFF){
                        d[0] ^= s[0]; d[1] ^= s[1]; d[2] ^= s[2];
                    }
                }
                else{
                    if(a == 0){
                        continue;
                    }
                    if(a == 0xFF){
                        d[0] = s[0]; d[1] = s[1]; d[2] = s[2];
                    }
                    else{
                        const int ia = 255 - a;
                        d[0] = static_cast<uint8_t>((s[0] * a + d[0] * ia) / 255);
                        d[1] = static_cast<uint8_t>((s[1] * a + d[1] * ia) / 255);
                        d[2] = static_cast<uint8_t>((s[2] * a + d[2] * ia) / 255);
                    }
                }
            }
        }
    }
}
}

struct FFScreenCapture::Impl {
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    IDXGIOutputDuplication* duplication = nullptr;
    ID3D11Texture2D* staging = nullptr;
    int width = 0;
    int height = 0;

    // 鼠标指针：Desktop Duplication 不会把指针合成进桌面纹理，需要按 GetCursorInfo + 指针形状手动绘制
    std::vector<uint8_t> pointerShape;
    DXGI_OUTDUPL_POINTER_SHAPE_INFO pointerInfo = {};
    bool hasPointerShape = false;
};

FFScreenCapture::FFScreenCapture()
{
}

FFScreenCapture::~FFScreenCapture()
{
    stop();
    wait();
    close();
}

bool FFScreenCapture::isOpened() const
{
    return opened;
}

void FFScreenCapture::releaseResources()
{
    if(lastFrame){
        av_frame_free(&lastFrame);
    }
    if(sws){
        sws_freeContext(sws);
        sws = nullptr;
    }
    if(impl){
        safeRelease(impl->staging);
        safeRelease(impl->duplication);
        safeRelease(impl->context);
        safeRelease(impl->device);
        delete impl;
        impl = nullptr;
    }
}

void FFScreenCapture::close()
{
    releaseResources();
    opened = false;
    frmQueue = nullptr;
}

bool FFScreenCapture::open(FFVFrameQueue* frameQueue, int fps)
{
    close();
    lastError.clear();
    if(frameQueue == nullptr){
        lastError = "frame queue is null";
        return false;
    }
    if(fps <= 0){
        fps = 60;
    }
    frmQueue = frameQueue;
    targetFps = fps;

    impl = new Impl();

    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                   D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                   D3D11_SDK_VERSION, &impl->device, &fl, &impl->context);
    if(FAILED(hr) || impl->device == nullptr){
        lastError = "D3D11CreateDevice failed";
        releaseResources();
        frmQueue = nullptr;
        return false;
    }

    IDXGIDevice* dxgiDev = nullptr;
    IDXGIAdapter* adapter = nullptr;
    IDXGIOutput* output = nullptr;
    IDXGIOutput1* output1 = nullptr;

    hr = impl->device->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&dxgiDev));
    if(SUCCEEDED(hr) && dxgiDev){
        hr = dxgiDev->GetAdapter(&adapter);
    }
    if(SUCCEEDED(hr) && adapter){
        hr = adapter->EnumOutputs(0, &output);
    }
    if(SUCCEEDED(hr) && output){
        hr = output->QueryInterface(__uuidof(IDXGIOutput1), reinterpret_cast<void**>(&output1));
    }
    if(SUCCEEDED(hr) && output1){
        hr = output1->DuplicateOutput(impl->device, &impl->duplication);
    }

    safeRelease(output1);
    safeRelease(output);
    safeRelease(adapter);
    safeRelease(dxgiDev);

    if(FAILED(hr) || impl->duplication == nullptr){
        lastError = "DXGI Desktop Duplication unavailable";
        releaseResources();
        frmQueue = nullptr;
        return false;
    }

    DXGI_OUTDUPL_DESC desc = {};
    impl->duplication->GetDesc(&desc);
    impl->width = static_cast<int>(desc.ModeDesc.Width);
    impl->height = static_cast<int>(desc.ModeDesc.Height);
    if(impl->width < 2 || impl->height < 2){
        lastError = "invalid desktop size";
        releaseResources();
        frmQueue = nullptr;
        return false;
    }
    // YUV420P 要求偶数宽高
    impl->width &= ~1;
    impl->height &= ~1;

    D3D11_TEXTURE2D_DESC sd = {};
    sd.Width = static_cast<UINT>(desc.ModeDesc.Width);
    sd.Height = static_cast<UINT>(desc.ModeDesc.Height);
    sd.MipLevels = 1;
    sd.ArraySize = 1;
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = impl->device->CreateTexture2D(&sd, nullptr, &impl->staging);
    if(FAILED(hr) || impl->staging == nullptr){
        lastError = "CreateTexture2D(staging) failed";
        releaseResources();
        frmQueue = nullptr;
        return false;
    }

    sws = sws_getContext(static_cast<int>(desc.ModeDesc.Width), static_cast<int>(desc.ModeDesc.Height),
                         AV_PIX_FMT_BGRA, impl->width, impl->height, AV_PIX_FMT_YUV420P,
                         SWS_BILINEAR, nullptr, nullptr, nullptr);
    if(sws == nullptr){
        lastError = "sws_getContext failed";
        releaseResources();
        frmQueue = nullptr;
        return false;
    }

    lastFrame = av_frame_alloc();
    if(lastFrame == nullptr){
        lastError = "av_frame_alloc failed";
        releaseResources();
        frmQueue = nullptr;
        return false;
    }
    lastFrame->format = AV_PIX_FMT_YUV420P;
    lastFrame->width = impl->width;
    lastFrame->height = impl->height;
    lastFrame->color_range = AVCOL_RANGE_MPEG;

    opened = true;
    return true;
}


void FFScreenCapture::run()
{
    if(!opened || impl == nullptr || impl->duplication == nullptr || impl->staging == nullptr
            || sws == nullptr || lastFrame == nullptr || frmQueue == nullptr){
        return;
    }

    using Clock = std::chrono::steady_clock;
    const auto frameInterval = std::chrono::microseconds(16667);
    const auto tolerance = std::chrono::microseconds(2000);
    auto gridNext = Clock::now();
    bool hasFrame = false;
    bool stagingDirty = false;

    ID3D11DeviceContext* ctx = impl->context;
    IDXGIOutputDuplication* dupl = impl->duplication;
    const int fullW = static_cast<int>(impl->width);
    const int fullH = static_cast<int>(impl->height);

    // 内容驱动采集：以 60Hz 等间隔时隙（gridNext）为基准等待桌面更新，并把时隙前到达的最新内容先复制到 staging。
    //  - 到达时隙且有新桌面内容：转换并入队
    //  - 到达时隙但桌面静止：复用上一帧补一帧，保持恒定 60fps
    // 到达时隙前的新帧只做 GPU 内复制，不重复转换，也不会被丢弃。
    while(!m_stop.load()){
        auto now = Clock::now();
        const long long remUs = std::chrono::duration_cast<std::chrono::microseconds>(gridNext - now).count();
        UINT timeoutMs = remUs > 0 ? static_cast<UINT>((remUs + 999) / 1000) : 0;
        if(timeoutMs > 20){
            timeoutMs = 20;
        }

        DXGI_OUTDUPL_FRAME_INFO info = {};
        IDXGIResource* res = nullptr;
        HRESULT hr = dupl->AcquireNextFrame(timeoutMs, &info, &res);
        auto after = Clock::now();

        bool emit = false;
        bool haveNew = false;
        if(hr == S_OK && res != nullptr){
            // 指针形状仅在形状变化时由 GetFramePointerShape 提供；位置/可见性在绘制时用 GetCursorInfo 获取
            if(info.PointerShapeBufferSize > 0){
                UINT req = 0;
                std::vector<uint8_t> buf(info.PointerShapeBufferSize);
                DXGI_OUTDUPL_POINTER_SHAPE_INFO pi = {};
                HRESULT mhr = dupl->GetFramePointerShape(info.PointerShapeBufferSize, buf.data(), &req, &pi);
                if(mhr == DXGI_ERROR_MORE_DATA){
                    buf.resize(req);
                    mhr = dupl->GetFramePointerShape(info.PointerShapeBufferSize, buf.data(), &req, &pi);
                }
                if(SUCCEEDED(mhr)){
                    impl->pointerInfo = pi;
                    impl->pointerShape.swap(buf);
                    impl->hasPointerShape = true;
                }
            }
            // 桌面新帧先复制到 staging（GPU 内复制，开销很小），到 60Hz 时隙再统一转换输出，
            // 避免把时隙前到达的最新内容丢掉。
            ID3D11Texture2D* tex = nullptr;
            if(SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&tex))) && tex){
                ctx->CopyResource(impl->staging, tex);
                safeRelease(tex);
                stagingDirty = true;
            }
            safeRelease(res);
            dupl->ReleaseFrame();
            if(!hasFrame || after + tolerance >= gridNext){
                if(stagingDirty){
                    emit = true;
                    haveNew = true;
                }
            }
        }
        else if(hr == DXGI_ERROR_WAIT_TIMEOUT){
            safeRelease(res);
            if(!hasFrame && !stagingDirty){
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
                continue;
            }
            if(stagingDirty){
                emit = true;
                haveNew = true;
            }
            else{
                emit = true; // 静态画面：补帧维持 60fps
                haveNew = false;
            }
        }
        else{
            safeRelease(res);
            if(hr == DXGI_ERROR_ACCESS_LOST){
                std::cerr << "screen capture: DXGI access lost, stop capture thread" << std::endl;
                break;
            }
            if(!hasFrame && !stagingDirty){
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
                continue;
            }
            if(stagingDirty){
                emit = true;
                haveNew = true;
            }
            else{
                emit = true;
                haveNew = false;
            }
        }

        if(emit){
            bool frameReady = false;
            if(haveNew){
                D3D11_MAPPED_SUBRESOURCE map = {};
                hr = ctx->Map(impl->staging, 0, D3D11_MAP_READ, 0, &map);
                if(SUCCEEDED(hr) && map.pData){
                    AVFrame* tmp = av_frame_alloc();
                    if(tmp){
                        tmp->format = AV_PIX_FMT_YUV420P;
                        tmp->width = fullW;
                        tmp->height = fullH;
                        tmp->color_range = AVCOL_RANGE_MPEG;
                        if(av_frame_get_buffer(tmp, 32) >= 0){
                            if(impl->hasPointerShape){
                                CURSORINFO ci = {};
                                ci.cbSize = sizeof(ci);
                                if(GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING)){
                                    drawCursor(static_cast<uint8_t*>(map.pData), static_cast<int>(map.RowPitch),
                                               fullW, fullH, impl->pointerShape, impl->pointerInfo,
                                               ci.ptScreenPos);
                                }
                            }
                            const uint8_t* src[4] = { static_cast<const uint8_t*>(map.pData), nullptr, nullptr, nullptr };
                            int srcStride[4] = { static_cast<int>(map.RowPitch), 0, 0, 0 };
                            sws_scale(sws, src, srcStride, 0, fullH, tmp->data, tmp->linesize);
                            av_frame_unref(lastFrame);
                            av_frame_move_ref(lastFrame, tmp);
                            hasFrame = true;
                            frameReady = true;
                            stagingDirty = false;
                        }
                        av_frame_free(&tmp);
                    }
                    ctx->Unmap(impl->staging, 0);
                }
            }
            else{
                frameReady = hasFrame;
            }

            if(frameReady){
                AVFrame* out = av_frame_clone(lastFrame);
                if(out){
                    // 队列最多缓存 2 帧，队列满时阻塞等待后端消费
                    frmQueue->enqueue(out);
                    av_frame_free(&out);
                }
            }

            auto afterEnq = Clock::now();
            if(afterEnq - gridNext > std::chrono::milliseconds(40)){
                // 长时间阻塞后重新对齐，避免连续补帧
                gridNext = afterEnq;
            }
            gridNext += frameInterval;
        }
    }
}
