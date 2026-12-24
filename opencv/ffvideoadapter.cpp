#include "ffvideoadapter.h"

FFVideoAdapter::FFVideoAdapter()
{

}

FFVideoAdapter::~FFVideoAdapter()
{
    if(sws_ctx){
        sws_freeContext(sws_ctx);
        sws_ctx = nullptr;
    }
}

void FFVideoAdapter::initSws(int width, int height)
{
    if(sws_ctx){
        sws_freeContext(sws_ctx);
        sws_ctx = nullptr;
    }
    sws_ctx = sws_getContext(
                width, height, AV_PIX_FMT_BGR24,
                width, height, AV_PIX_FMT_YUV420P,
                SWS_BICUBIC | SWS_ACCURATE_RND, nullptr, nullptr, nullptr
                );

    lastW = width;
    lastH = height;

    if (!sws_ctx) {
        std::cerr << "Error: Could not initialize SwsContext!" << std::endl;
        return;
    }
}


AVFrame *FFVideoAdapter::convertMatToFrame(const cv::Mat& bgrMat)
{
    AVFrame* frame = av_frame_alloc();
    if (!frame) {
        std::cerr << "Error: Could not allocate video frame!" << std::endl;
        return nullptr;
    }

    int width = bgrMat.cols;
    int height = bgrMat.rows;
    frame->format = AV_PIX_FMT_YUV420P;
    frame->width = width;
    frame->height = height;

    int ret = av_frame_get_buffer(frame, 0);
    if (ret < 0) {
        std::cerr << "Error: Could not allocate the video frame data!" << std::endl;
        av_frame_free(&frame);
        return nullptr;
    }

    int bgrLinesize[1] = { static_cast<int>(bgrMat.step) };
    const uint8_t* bgrData[1] = { bgrMat.data };

    if(sws_ctx == nullptr || lastW != width ||lastH != height){
        initSws(width,height);
    }
    sws_scale(
                sws_ctx, bgrData, bgrLinesize, 0, height,
                frame->data, frame->linesize
                );


    return frame;
}

cv::Mat FFVideoAdapter::convertFrameToMat(AVFrame *frame)
{
    int width = frame->width;
    int height = frame->height;

    // 按行拷贝，兼容解码器输出带行对齐填充（linesize > width）的帧
    cv::Mat yuvMat(height * 3 / 2, width, CV_8UC1);
    for(int y = 0; y < height; ++y){
        memcpy(yuvMat.data + static_cast<size_t>(y) * width,
               frame->data[0] + static_cast<size_t>(y) * frame->linesize[0],
               static_cast<size_t>(width));
    }
    const int cw = width / 2;
    const int ch = height / 2;
    uint8_t* uDst = yuvMat.data + static_cast<size_t>(width) * height;
    uint8_t* vDst = uDst + static_cast<size_t>(cw) * ch;
    for(int y = 0; y < ch; ++y){
        memcpy(uDst + static_cast<size_t>(y) * cw,
               frame->data[1] + static_cast<size_t>(y) * frame->linesize[1],
               static_cast<size_t>(cw));
        memcpy(vDst + static_cast<size_t>(y) * cw,
               frame->data[2] + static_cast<size_t>(y) * frame->linesize[2],
               static_cast<size_t>(cw));
    }

    cv::Mat bgrMat;
    cv::cvtColor(yuvMat, bgrMat, cv::COLOR_YUV2BGR_I420);

    return bgrMat;
}


