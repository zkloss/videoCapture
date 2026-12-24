#ifndef FFFACEDETECTOR_H
#define FFFACEDETECTOR_H

#include<opencv2/opencv.hpp>
#include<atomic>
#include"ffvideoadapter.h"

// 实时美颜处理器：按肤色区域做磨皮（保边平滑）与美白（提亮），
// 只处理画面中的肤色像素，避免把眼睛、眉毛、嘴唇和背景一起糊掉。
class FFFaceDetector
{
public:
    FFFaceDetector();
    ~FFFaceDetector();

    void init();
    AVFrame* detectFace(AVFrame* frame);

    void setSmoothValue(int value);
    void setWhiteValue(int value);

private:
    FFVideoAdapter* adapter = nullptr;

    std::atomic<int> smoothValue;
    std::atomic<int> whiteValue;
};

#endif // FFFACEDETECTOR_H
