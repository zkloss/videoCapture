#include "ffoverlayprocessor.h"
#include <cmath>
#include <cstring>

FFOverlayProcessor::FFOverlayProcessor()
{

}

FFOverlayProcessor::~FFOverlayProcessor()
{
    if(adapter){
        delete adapter;
        adapter = nullptr;
    }
    if(fullFrameSws){
        sws_freeContext(fullFrameSws);
        fullFrameSws = nullptr;
    }
    if(fullFrameCanvas){
        av_frame_unref(fullFrameCanvas);
        av_frame_free(&fullFrameCanvas);
    }
}

void FFOverlayProcessor::init()
{
    adapter = new FFVideoAdapter();
    background = cv::Mat::zeros(1080,1920,CV_8UC3);
}

void FFOverlayProcessor::sendOverlayImage(AVFrame *frame, int x, int y, int w, int h)
{
    std::lock_guard<std::mutex>lock(mutex);
    if(frame == nullptr){
        std::cout << "nullptr" << std::endl;
        return;
    }
    cv::Mat mat = adapter->convertFrameToMat(frame);
    overlayImage(mat,x,y,w,h);

    av_frame_unref(frame);
    av_frame_free(&frame);
}

void FFOverlayProcessor::sendOverlayImage(cv::Mat &mat, int x, int y, int w, int h)
{
    overlayImage(mat,x,y,w,h);
}

void FFOverlayProcessor::setOutputSize(int w, int h)
{
    w &= ~1;
    h &= ~1;
    if(w < 2 || h < 2){
        return;
    }
    std::lock_guard<std::mutex> lock(mutex);
    if(canvasWidth == w && canvasHeight == h){
        return;
    }
    canvasWidth = w;
    canvasHeight = h;
    if(fullFrameCanvas){
        av_frame_unref(fullFrameCanvas);
        av_frame_free(&fullFrameCanvas);
        fullFrameCanvas = nullptr;
    }
    fullFrameMode = false;
}

void FFOverlayProcessor::setBackgroundFullFrame(AVFrame *frame)
{
    if(frame == nullptr){
        return;
    }

    if(frame->format != AV_PIX_FMT_YUV420P || frame->width <= 0 || frame->height <= 0){
        // 非 YUV420P 输入走通用 OpenCV 路径
        setBackgroundFullFrameOpenCV(frame);
        return;
    }

    std::lock_guard<std::mutex> lock(mutex);

    const int cw = canvasWidth;
    const int ch = canvasHeight;
    const int w = frame->width;
    const int h = frame->height;
    const double scale = std::min(double(cw) / w, double(ch) / h);
    int newW = std::max(2, static_cast<int>(std::lround(w * scale)) & ~1);
    int newH = std::max(2, static_cast<int>(std::lround(h * scale)) & ~1);
    newW = std::min(newW, cw);
    newH = std::min(newH, ch);
    const int offX = ((cw - newW) / 2) & ~1;
    const int offY = ((ch - newH) / 2) & ~1;

    if(fullFrameCanvas == nullptr){
        fullFrameCanvas = av_frame_alloc();
        if(fullFrameCanvas == nullptr){
            av_frame_unref(frame);
            av_frame_free(&frame);
            return;
        }
        fullFrameCanvas->format = AV_PIX_FMT_YUV420P;
        fullFrameCanvas->width = cw;
        fullFrameCanvas->height = ch;
        if(av_frame_get_buffer(fullFrameCanvas, 32) < 0){
            av_frame_unref(fullFrameCanvas);
            av_frame_free(&fullFrameCanvas);
            fullFrameCanvas = nullptr;
            av_frame_unref(frame);
            av_frame_free(&frame);
            return;
        }
    }

    // 尺寸一致时直接按行拷贝：零缩放、零插值，保证屏幕文字逐像素清晰
    const bool exactCopy = (newW == w && newH == h && offX == 0 && offY == 0 && cw == w && ch == h);

    if(fullFrameSws == nullptr || srcWidth != w || srcHeight != h || srcFormat != frame->format
            || dstWidth != newW || dstHeight != newH){
        if(!exactCopy){
            fullFrameSws = sws_getCachedContext(fullFrameSws, w, h, static_cast<AVPixelFormat>(frame->format),
                                                newW, newH, AV_PIX_FMT_YUV420P, SWS_FAST_BILINEAR,
                                                nullptr, nullptr, nullptr);
            if(fullFrameSws == nullptr){
                av_frame_unref(frame);
                av_frame_free(&frame);
                return;
            }
        }
        srcWidth = w;
        srcHeight = h;
        srcFormat = frame->format;
        dstWidth = newW;
        dstHeight = newH;
    }
    offsetX = offX;
    offsetY = offY;

    // 上一帧的编码克隆可能还持有画布缓冲，先确保可写
    if(av_frame_make_writable(fullFrameCanvas) < 0){
        av_frame_unref(frame);
        av_frame_free(&frame);
        return;
    }

    if(exactCopy){
        for(int p = 0; p < 3; ++p){
            const int rows = (p == 0) ? ch : ch / 2;
            const int bytes = (p == 0) ? cw : cw / 2;
            const int srcStride = frame->linesize[p];
            const int dstStride = fullFrameCanvas->linesize[p];
            const uint8_t* src = frame->data[p];
            uint8_t* dst = fullFrameCanvas->data[p];
            for(int y = 0; y < rows; ++y){
                memcpy(dst + y * dstStride, src + y * srcStride, static_cast<size_t>(bytes));
            }
        }
    }
    else{
        // 黑边：Y = 16, UV = 128（有限范围黑色）
        memset(fullFrameCanvas->data[0], 16, static_cast<size_t>(fullFrameCanvas->linesize[0]) * ch);
        memset(fullFrameCanvas->data[1], 128, static_cast<size_t>(fullFrameCanvas->linesize[1]) * (ch / 2));
        memset(fullFrameCanvas->data[2], 128, static_cast<size_t>(fullFrameCanvas->linesize[2]) * (ch / 2));

        uint8_t* dstData[4] = {
            fullFrameCanvas->data[0] + offsetY * fullFrameCanvas->linesize[0] + offsetX,
            fullFrameCanvas->data[1] + (offsetY / 2) * fullFrameCanvas->linesize[1] + offsetX / 2,
            fullFrameCanvas->data[2] + (offsetY / 2) * fullFrameCanvas->linesize[2] + offsetX / 2,
            nullptr
        };

        sws_scale(fullFrameSws, frame->data, frame->linesize, 0, h, dstData, fullFrameCanvas->linesize);
    }

    fullFrameMode = true;

    // 只对实际画面区域做锐化：直播推流缩放到 1920x1080 后避免对黑边/整幅画布做无效计算
    applyLumaSharpen(fullFrameCanvas, offsetX, offsetY, newW, newH);

    av_frame_unref(frame);
    av_frame_free(&frame);
}

void FFOverlayProcessor::applyLumaSharpen(AVFrame *frame, int x, int y, int w, int h)
{
    if(frame == nullptr || frame->data[0] == nullptr || w < 8 || h < 8){
        return;
    }
    uint8_t* data = frame->data[0] + static_cast<size_t>(y) * frame->linesize[0] + x;
    const int stride = frame->linesize[0];
    sharpenScratch.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
    uint8_t* tmp = sharpenScratch.data();

    // 水平方向 [1,2,1]/4 模糊
    for(int row = 0; row < h; ++row){
        const uint8_t* src = data + static_cast<size_t>(row) * stride;
        uint8_t* dst = tmp + static_cast<size_t>(row) * w;
        dst[0] = src[0];
        dst[w - 1] = src[w - 1];
        for(int col = 1; col < w - 1; ++col){
            dst[col] = static_cast<uint8_t>((src[col - 1] + 2 * src[col] + src[col + 1] + 2) >> 2);
        }
    }

    // 垂直方向 [1,2,1]/4 模糊后做非锐化掩蔽（unsharp mask）
    const float amount = 0.55f;
    for(int row = 0; row < h; ++row){
        uint8_t* dst = data + static_cast<size_t>(row) * stride;
        const uint8_t* curT = tmp + static_cast<size_t>(row) * w;
        const uint8_t* upT = tmp + static_cast<size_t>(row > 0 ? row - 1 : 0) * w;
        const uint8_t* downT = tmp + static_cast<size_t>(row + 1 < h ? row + 1 : row) * w;
        for(int col = 0; col < w; ++col){
            const int center = dst[col];
            const int blur = (upT[col] + 2 * curT[col] + downT[col] + 2) >> 2;
            int value = center + static_cast<int>(amount * (center - blur));
            // 屏幕采集为有限范围 Y(16~235)，限制过冲避免出现不自然的白边/黑边
            if(value < 16) value = 16;
            else if(value > 235) value = 235;
            dst[col] = static_cast<uint8_t>(value);
        }
    }
}

void FFOverlayProcessor::setBackgroundFullFrameOpenCV(AVFrame *frame)
{
    std::lock_guard<std::mutex> lock(mutex);
    cv::Mat mat = adapter->convertFrameToMat(frame);
    av_frame_unref(frame);
    av_frame_free(&frame);

    if(mat.empty()){
        return;
    }

    const int cw = canvasWidth;
    const int ch = canvasHeight;
    if(background.rows != ch || background.cols != cw || background.type() != CV_8UC3){
        background = cv::Mat::zeros(ch, cw, CV_8UC3);
    }
    else{
        background.setTo(cv::Scalar(0, 0, 0));
    }

    const double scale = std::min(double(cw) / mat.cols, double(ch) / mat.rows);
    const int newW = std::max(1, static_cast<int>(std::lround(mat.cols * scale)));
    const int newH = std::max(1, static_cast<int>(std::lround(mat.rows * scale)));
    const int offX = (cw - newW) / 2;
    const int offY = (ch - newH) / 2;

    cv::Mat resized;
    const int interpolation = (scale < 1.0) ? cv::INTER_AREA : cv::INTER_CUBIC;
    cv::resize(mat, resized, cv::Size(newW, newH), 0, 0, interpolation);
    resized.copyTo(background(cv::Rect(offX, offY, newW, newH)));

    fullFrameMode = false;
}

void FFOverlayProcessor::resetBackground()
{
    // 复用已分配的画布，避免每帧重新分配清零
    if(background.rows == canvasHeight && background.cols == canvasWidth && background.type() == CV_8UC3){
        background.setTo(cv::Scalar(0, 0, 0));
    }
    else if(!background.empty()){
        background.release();
        background = cv::Mat::zeros(canvasHeight, canvasWidth, CV_8UC3);
    }
    fullFrameMode = false;
}

AVFrame *FFOverlayProcessor::getOverlayFrame()
{
    std::lock_guard<std::mutex>lock(mutex);
    if(fullFrameMode && fullFrameCanvas){
        return av_frame_clone(fullFrameCanvas);
    }
    AVFrame* frame = adapter->convertMatToFrame(background.clone());
    return frame;
}

void FFOverlayProcessor::overlayImage(cv::Mat &foreground, int x, int y, int w, int h)
{

    // 确定叠加区域的边界（基于调整后的大小）
    int x1 = std::max(x, 0);
    int y1 = std::max(y, 0);
    int x2 = std::min(x + w, background.cols);
    int y2 = std::min(y + h, background.rows);

    // 检查叠加区域是否有效
    if (x1 >= x2 || y1 >= y2) return;

    // 首先将前景图像调整到指定大小
    cv::Mat resized_foreground;
    cv::resize(foreground, resized_foreground, cv::Size(w, h));

    // 计算叠加区域在调整后的前景图上的对应区域
    int fg_x1 = x1 - x;
    int fg_y1 = y1 - y;
    int fg_x2 = fg_x1 + (x2 - x1);
    int fg_y2 = fg_y1 + (y2 - y1);

    // 验证并调整前景ROI坐标
    if (fg_x1 < 0 || fg_y1 < 0 || fg_x2 > resized_foreground.cols || fg_y2 > resized_foreground.rows) {
        fg_x1 = std::max(fg_x1, 0);
        fg_y1 = std::max(fg_y1, 0);
        fg_x2 = std::min(fg_x2, resized_foreground.cols);
        fg_y2 = std::min(fg_y2, resized_foreground.rows);

        if (fg_x1 >= fg_x2 || fg_y1 >= fg_y2) {
            std::cerr << "Adjusted foreground ROI still invalid" << std::endl;
            return;
        }
    }

    // 创建前景图的裁剪区域
    cv::Rect roi_fg(fg_x1, fg_y1, fg_x2 - fg_x1, fg_y2 - fg_y1);
    cv::Mat foreground_roi = resized_foreground(roi_fg);

    // 创建背景图的目标区域
    cv::Rect roi_bg(x1, y1, x2 - x1, y2 - y1);
    cv::Mat background_roi = background(roi_bg);

    // 将前景图叠加到背景图上
    foreground_roi.copyTo(background_roi);
}
