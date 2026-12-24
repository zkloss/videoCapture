#ifndef FFMUXER_H
#define FFMUXER_H

#include <iostream>
#include <mutex>
#include <thread>
#include <chrono>
extern "C" {
#include <libavformat/avformat.h>
#include<libavcodec/avcodec.h>
#include<libavutil/opt.h>
}

class FFMuxer {
public:
    FFMuxer();
    ~FFMuxer();

    bool init(const std::string& url_,std::string const& format_ = "mp4");
    void addStream(AVCodecContext* codecCtx);
    int mux(AVPacket* packet);
    void writeHeader();
    void writeTrailer();

    int getAStreamIndex();
    int getVStreamIndex();

    bool isHeaderWritten() const { return headerFlag; }
    const std::string& getLastError() const { return lastError; }
    void setLastError(const std::string& err) { lastError = err; }
    // 查询当前 FFmpeg 构建是否包含指定输出协议（rtmp/rtmps/srt 等）
    static bool protocolSupported(const char* name);
    // 查询当前 FFmpeg 构建是否包含指定输出封装器（flv/mpegts/mp4/rtsp 等）
    static bool outputFormatSupported(const char* name);
    // 当前是否为网络推流输出（flv/mpegts/rtsp），用于选择低延迟编码参数
    bool isNetworkOutput() const { return format == "flv" || format == "mpegts" || format == "rtsp"; }

    void close();

private:
    bool initMuxer();
    void printError(int ret);

private:
    std::string url;
    std::string format;
    std::string lastError;

    AVFormatContext* fmtCtx = nullptr;
    AVCodecContext* aCodecCtx = nullptr;
    AVCodecContext* vCodecCtx = nullptr;

    AVStream* aStream = nullptr;
    AVStream* vStream = nullptr;

    int aStreamIndex = -1;
    int vStreamIndex = -1;

    bool headerFlag = false;
    bool trailerFlag = false;
    bool readyFlag = false;
    int streamCount = 0;

    std::mutex mutex;
};

#endif // FFMUXER_H
