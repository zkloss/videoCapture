#ifndef FFAUDIOLOOPBACK_H
#define FFAUDIOLOOPBACK_H

#include "thread/ffthread.h"
#include <string>
#include <vector>

struct AVFrame;
class FFAFrameQueue;

// Windows WASAPI 桌面音频内录（Loopback）：
// 直接采集系统默认播放设备正在输出的声音，不依赖 virtual-audio-capturer / Stereo Mix。
// 输出与现有音频滤镜一致的 48kHz 双声道 FLTP、1024 采样/帧；无声音播放时补静音帧保持节奏。
class FFAudioLoopback : public FFThread
{
public:
    FFAudioLoopback();
    ~FFAudioLoopback() override;

    bool open(FFAFrameQueue* frameQueue);
    void close();
    bool isOpened() const;
    const std::string& getLastError() const { return lastError; }

    void run() override;

private:
    struct Impl;
    Impl* impl = nullptr;
    FFAFrameQueue* frmQueue = nullptr;
    bool opened = false;
    std::string lastError;
};

#endif // FFAUDIOLOOPBACK_H
