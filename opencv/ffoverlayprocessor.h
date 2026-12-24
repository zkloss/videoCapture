#ifndef FFOVERLAYPROCESSOR_H
#define FFOVERLAYPROCESSOR_H

#include<opencv2/opencv.hpp>
#include"ffvideoadapter.h"
#include<vector>

extern "C"{
#include<libswscale/swscale.h>
#include<libavutil/frame.h>
}

class FFOverlayProcessor
{
public:
    FFOverlayProcessor();
    ~FFOverlayProcessor();

    void init();
    void sendOverlayImage(AVFrame* frame,int x,int y,int w,int h);
    void sendOverlayImage(cv::Mat &mat,int x,int y,int w,int h);
    // 设置单路全画幅合成的输出画布尺寸（决定录制视频分辨率）
    void setOutputSize(int w, int h);
    // 单路视频：保持原始宽高比铺满输出画布（不足部分留黑边）；尺寸一致时像素直通拷贝
    void setBackgroundFullFrame(AVFrame* frame);
    void resetBackground();
    AVFrame* getOverlayFrame();
private:
    void overlayImage(cv::Mat &foreground,int x,int y,int w,int h);
    void setBackgroundFullFrameOpenCV(AVFrame* frame);
    void applyLumaSharpen(AVFrame* frame, int x, int y, int w, int h);

private:
    cv::Mat background;
    FFVideoAdapter* adapter = nullptr;

    int canvasWidth = 1920;
    int canvasHeight = 1080;

    // 单路视频 YUV 直通缩放画布：避免 RGB 往返转换，保证录制帧率
    SwsContext* fullFrameSws = nullptr;
    int srcWidth = 0;
    int srcHeight = 0;
    int srcFormat = AV_PIX_FMT_NONE;
    int dstWidth = 0;
    int dstHeight = 0;
    int offsetX = 0;
    int offsetY = 0;
    AVFrame* fullFrameCanvas = nullptr;
    bool fullFrameMode = false;
    std::vector<uint8_t> sharpenScratch;

    std::mutex mutex;
};

#endif // FFOVERLAYPROCESSOR_H
