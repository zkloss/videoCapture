#ifndef FFSCREENCAPTURE_H
#define FFSCREENCAPTURE_H

#include "thread/ffthread.h"
#include <string>

struct AVFrame;
struct SwsContext;

class FFVFrameQueue;

// 基于 DXGI Desktop Duplication 的屏幕采集线程。
// 直接使用 D3D11 复制桌面纹理到 staging 纹理并回读 BGRA，再由 swscale 转为 YUV420P。
// 相比 gdigrab / FFmpeg ddagrab 滤镜图：
//  - 可在 2560x1600 下稳定输出 60fps，避免滤镜图回读抖动导致的重复/丢帧
//  - 采集线程自带 60Hz 节拍：桌面无变化时复用上一帧，有变化时取最新桌面帧
class FFScreenCapture : public FFThread
{
public:
    FFScreenCapture();
    ~FFScreenCapture() override;

    bool open(FFVFrameQueue* frameQueue, int fps = 60);
    void close();
    bool isOpened() const;
    const std::string& getLastError() const { return lastError; }

    void run() override;

private:
    void releaseResources();

private:
    struct Impl;
    Impl* impl = nullptr;
    FFVFrameQueue* frmQueue = nullptr;
    AVFrame* lastFrame = nullptr;
    SwsContext* sws = nullptr;
    int targetFps = 60;
    bool opened = false;
    std::string lastError;
};

#endif // FFSCREENCAPTURE_H
