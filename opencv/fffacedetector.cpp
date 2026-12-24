#include "fffacedetector.h"

#include <algorithm>
#include <iostream>

extern "C" {
#include <libavutil/frame.h>
}

FFFaceDetector::FFFaceDetector()
{
    smoothValue = 0;
    whiteValue = 0;
}

FFFaceDetector::~FFFaceDetector()
{
    if(adapter){
        delete adapter;
        adapter = nullptr;
    }
}

void FFFaceDetector::init()
{
    if(!adapter){
        adapter = new FFVideoAdapter();
    }
}

AVFrame* FFFaceDetector::detectFace(AVFrame *frame)
{
    const int smooth = smoothValue.load();
    const int white = whiteValue.load();
    if(!frame || (smooth <= 0 && white <= 0) || !adapter){
        return frame;
    }

    cv::Mat bgr = adapter->convertFrameToMat(frame);
    if(bgr.empty()){
        return frame;
    }

    // YCrCb 肤色范围（覆盖大多数自然肤色，同时排除高饱和衣物与灰白背景）
    cv::Mat ycrcb;
    cv::cvtColor(bgr, ycrcb, cv::COLOR_BGR2YCrCb);
    cv::Mat mask;
    cv::inRange(ycrcb, cv::Scalar(40, 133, 77), cv::Scalar(255, 180, 130), mask);

    cv::Mat kernel = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(5, 5));
    cv::morphologyEx(mask, mask, cv::MORPH_OPEN, kernel);
    cv::morphologyEx(mask, mask, cv::MORPH_CLOSE, kernel);

    const double skinRatio = static_cast<double>(cv::countNonZero(mask))
            / static_cast<double>(mask.cols * mask.rows);

    // 肤色像素极少（背光、光线偏冷或摄像头没拍到人）时，对整个画面做减半强度的处理，
    // 保证开启美颜后画面一定有可见变化，而不是完全没反应。
    const bool globalFallback = (skinRatio < 0.008);
    float maskScale = 1.0f;
    cv::Rect bbox(0, 0, bgr.cols, bgr.rows);
    if(globalFallback){
        mask.setTo(255);
        maskScale = 0.55f;
    }
    else{
        // 先按原始肤色区域求包围盒，再做羽化；避免在模糊后的全画面掩码上做逐像素扫描
        std::vector<cv::Point> pts;
        cv::findNonZero(mask, pts);
        if(pts.empty()){
            return frame;
        }
        bbox = cv::boundingRect(pts) & cv::Rect(0, 0, bgr.cols, bgr.rows);
        // 羽化肤色边缘，避免磨皮区域出现硬边
        cv::GaussianBlur(mask, mask, cv::Size(0, 0), 4.0);
    }

    // 磨皮：半分辨率高斯模糊再放大，速度快且足够平滑；只混合到肤色区域，保留五官与发丝
    cv::Mat blurred;
    if(smooth > 0){
        cv::Mat small, smallBlur;
        cv::resize(bgr, small, cv::Size(), 0.5, 0.5, cv::INTER_AREA);
        const double sigma = 1.0 + std::min(smooth, 10) * 0.75;
        cv::GaussianBlur(small, smallBlur, cv::Size(0, 0), sigma);
        cv::resize(smallBlur, blurred, bgr.size(), 0, 0, cv::INTER_LINEAR);
    }

    // 磨皮强度：1 档就有可感知变化，10 档约 0.8
    const float smoothStrength = (smooth > 0)
            ? static_cast<float>(0.12 + 0.68 * std::min(smooth, 10) / 10.0)
            : 0.0f;
    // 美白强度：30 档约 +66 亮度，7~8 档约 +15~18，肉眼可见但不至于过曝
    const float whiteAdd = static_cast<float>(white) * 2.2f;

    for(int y = bbox.y; y < bbox.y + bbox.height; ++y){
        uchar* p = bgr.ptr<uchar>(y);
        const uchar* bp = blurred.empty() ? nullptr : blurred.ptr<uchar>(y);
        const uchar* mp = mask.ptr<uchar>(y);
        for(int x = bbox.x; x < bbox.x + bbox.width; ++x){
            const float m = static_cast<float>(mp[x]) * (1.0f / 255.0f) * maskScale;
            if(m <= 0.002f){
                continue;
            }
            const float sm = smoothStrength * m;
            const float add = whiteAdd * m;
            uchar* pixel = p + x * 3;
            for(int c = 0; c < 3; ++c){
                float v = static_cast<float>(pixel[c]);
                if(bp && sm > 0.0f){
                    v = v * (1.0f - sm) + static_cast<float>(bp[x * 3 + c]) * sm;
                }
                v += add;
                pixel[c] = cv::saturate_cast<uchar>(v);
            }
        }
    }

    AVFrame* faceFrame = adapter->convertMatToFrame(bgr);
    if(!faceFrame){
        return frame;
    }
    faceFrame->pts = frame->pts;

    av_frame_unref(frame);
    av_frame_free(&frame);
    return faceFrame;
}

void FFFaceDetector::setSmoothValue(int value)
{
    smoothValue.store(value);
}

void FFFaceDetector::setWhiteValue(int value)
{
    whiteValue.store(value);
}
