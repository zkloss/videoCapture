#ifndef FFVEncoder_H
#define FFVEncoder_H

#include<mutex>
extern "C"
{
#include<libavformat/avformat.h>
#include<libavutil/time.h>
#include<libavcodec/avcodec.h>
}


class FFVPacketQueue;

struct FFVEncoderPars{
    int width;
    int height;
    int biteRate;
    enum AVPixelFormat videoFmt;
    AVRational frameRate;
};

class FFVEncoder
{
public:
    FFVEncoder();
    ~FFVEncoder();

    void init(FFVPacketQueue* pktQueue_);
    void close();
    void wakeAllThread();

    int encode(AVFrame* frame,int streamIndex,int64_t pts,AVRational timeBase);
    // 停止录制时冲刷编码器内部缓存的延迟帧，避免丢失末尾画面
    int flush(int streamIndex);
    AVCodecContext *getCodecCtx();
    FFVEncoderPars* getEncoderPars();
    void initVideo(AVFrame* frame,AVRational fps);
    // 推流模式使用低延迟 CBR 码率控制；本地录制使用高画质 VBR
    void setStreaming(bool streaming);

private:
    void printError(int ret);
private:
    FFVPacketQueue* pktQueue = nullptr;
    AVCodecContext* codecCtx = nullptr;
    FFVEncoderPars* vPars = nullptr;
    int64_t lastPts = -1;
    bool streaming = false;

    std::mutex mutex;
};

#endif // FFVEncoder_H
