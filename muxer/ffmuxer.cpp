#include "ffmuxer.h"
#include <cstring>
#
FFMuxer::FFMuxer()
: headerFlag(false), trailerFlag(false)
{
}

FFMuxer::~FFMuxer() {
    writeTrailer();
    close();
}

bool FFMuxer::init(const std::string& url_,std::string const& format_) {
    std::lock_guard<std::mutex> lock(mutex);
    url = url_;
    format = format_;
    return initMuxer();
}

static std::string avErrorString(int err)
{
    char errorBuffer[AV_ERROR_MAX_STRING_SIZE] = {0};
    if(av_strerror(err, errorBuffer, sizeof(errorBuffer)) < 0){
        return "未知错误";
    }
    return std::string(errorBuffer);
}

bool FFMuxer::protocolSupported(const char* name)
{
    if(name == nullptr){
        return false;
    }
    void* opaque = nullptr;
    const char* proto = nullptr;
    while((proto = avio_enum_protocols(&opaque, 1)) != nullptr){
        if(strcmp(proto, name) == 0){
            return true;
        }
    }
    return false;
}

bool FFMuxer::outputFormatSupported(const char* name)
{
    if(name == nullptr){
        return false;
    }
    return av_guess_format(name, nullptr, nullptr) != nullptr;
}

bool FFMuxer::initMuxer() {
//    std::cout << "url = " << url << std::endl;
//    std::cout << "format = "<< format << std::endl;
    lastError.clear();

    int ret = avformat_alloc_output_context2(&fmtCtx, nullptr,format.c_str(), url.c_str());
    if (ret < 0) {
        const std::string err = avErrorString(ret);
        std::cerr << "Alloc Output Context Fail !" << std::endl;
        printError(ret);
        lastError = "无法初始化输出封装器（format=" + format + "）：" + err;
        fmtCtx = nullptr;
        return false;
    }

    AVDictionary *opts = nullptr;
    if(format == "rtsp"){
        // RTSP 协议选项必须通过 avio_open2 传递，才会作用到协议层
        av_dict_set(&opts, "rtsp_transport", "tcp", 0);
        av_dict_set(&opts, "timeout", "5000000", 0); // 5 秒连接/读写超时（微秒）
    }
    else if(format == "flv" || format == "mpegts"){
        // 网络推流：关闭 Nagle、设置读写超时，避免网络抖动时无限阻塞
        av_dict_set(&opts, "rw_timeout", "15000000", 0);
        av_dict_set(&opts, "tcp_nodelay", "1", 0);
        if(format == "flv"){
            av_dict_set(&opts, "rtmp_live", "live", 0);
        }
        // 每个音视频包写出后立即发送，降低直播延迟
        fmtCtx->flags |= AVFMT_FLAG_FLUSH_PACKETS;
    }

    ret = avio_open2(&fmtCtx->pb, url.c_str(), AVIO_FLAG_WRITE, nullptr, &opts);
    av_dict_free(&opts);

    if (ret < 0) {
        const std::string err = avErrorString(ret);
        printError(ret);
        const bool isNetworkProto = format == "rtsp" || format == "flv";
        if(ret == AVERROR_PROTOCOL_NOT_FOUND || err.find("Protocol not found") != std::string::npos){
            lastError = "当前版本的 FFmpeg 未包含推流所需的网络协议（Protocol not found），无法推流";
        }
        else if(format == "rtsp"){
            lastError = "无法连接到 RTSP 服务器：" + url + "（" + err + "）";
        }
        else if(format == "flv" || format == "mpegts"){
            lastError = "无法连接到推流服务器：" + url + "（" + err + "）。请检查地址、端口、防火墙以及服务器是否已启动推流服务";
        }
        else{
            lastError = "无法写入输出文件：" + url + "（" + err + "）。请检查路径是否存在、是否有写入权限，或文件是否被其他程序占用";
        }
        std::cerr << lastError << std::endl;
        if(fmtCtx->pb){
            avio_closep(&fmtCtx->pb);
        }
        avformat_free_context(fmtCtx);
        fmtCtx = nullptr;
        return false;
    }

//    std::cout << "init muxer finish!" << std::endl;
    return true;
}

void FFMuxer::printError(int ret) {
    char errorBuffer[AV_ERROR_MAX_STRING_SIZE];
    int res = av_strerror(ret, errorBuffer, sizeof(errorBuffer));
    if (res < 0) {
        std::cerr << "Unknow Error!" << std::endl;
    } else {
        std::cerr << "Error:" << errorBuffer << std::endl;
    }
}

void FFMuxer::addStream(AVCodecContext* codecCtx) {
    std::lock_guard<std::mutex> lock(mutex);  // 保护流添加和状态变量

    AVStream* stream = avformat_new_stream(fmtCtx, nullptr);
    if (!stream) {
        std::cerr << "New Stream Fail !" << std::endl;
        return;
    }

    int ret = avcodec_parameters_from_context(stream->codecpar, codecCtx);
    if (ret < 0) {
        std::cerr << "Copy Parameters From Context Fail !" << std::endl;
        printError(ret);
        return;
    }

    stream->time_base = codecCtx->time_base;
    if (codecCtx->codec_type == AVMEDIA_TYPE_AUDIO) {
        aCodecCtx = codecCtx;
        aStream = stream;
        aStreamIndex = stream->index;
    }
    else if (codecCtx->codec_type == AVMEDIA_TYPE_VIDEO) {
        vCodecCtx = codecCtx;
        vStream = stream;
        vStreamIndex = stream->index;
    }

    streamCount++;
//    std::cout << "streamCout = "<< streamCount <<std::endl;
    if (streamCount == 2) {
        readyFlag = true;  // 直接赋值，由锁保证可见性
    }
}

int FFMuxer::mux(AVPacket* packet) {
//    std::cout << "mux!!!!" << std::endl;
    std::lock_guard<std::mutex> lock(mutex);  // 保护整个mux过程
    if (trailerFlag) {
        return 1;
    }

    int streamIndex = packet->stream_index;
    AVRational srcTimeBase, dstTimeBase;

    if (streamIndex == aStreamIndex) {
        srcTimeBase = aCodecCtx->time_base;
        dstTimeBase = aStream->time_base;
    }
    else if (streamIndex == vStreamIndex) {
        srcTimeBase = vCodecCtx->time_base;
        dstTimeBase = vStream->time_base;
    }
    else {
        return -1;  // 无效的流索引
    }

    packet->pts = av_rescale_q(packet->pts, srcTimeBase, dstTimeBase);
    packet->dts = av_rescale_q(packet->dts, srcTimeBase, dstTimeBase);
    packet->duration = av_rescale_q(packet->duration, srcTimeBase, dstTimeBase);

    if (packet->pts == AV_NOPTS_VALUE || packet->dts == AV_NOPTS_VALUE || packet->pts < 0) {
        // 无效时间戳：丢弃该包（内存由调用方释放）
        return 0;
    }

    if(fmtCtx == nullptr){
        return 0;
    }

    int ret = av_write_frame(fmtCtx, packet);

    if (ret < 0) {
        std::cerr << "Mux Fail !" << std::endl;
        printError(ret);
        return -1;
    }

    return 0;
}

void FFMuxer::writeHeader() {
    // 等待音视频两路编码流都完成注册；冷启动/调试构建下编码器初始化可能较慢，预留 15 秒
    for(int waited = 0; !readyFlag && waited < 15000; waited += 10){
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if(!readyFlag){
        lastError = "音视频编码器未能在限定时间内就绪，无法写入文件头";
        std::cerr << lastError << std::endl;
        return;
    }
//    std::cout << "write header ready" << std::endl;

    std::lock_guard<std::mutex> lock(mutex);  // 保护头文件写入状态
//    std::cout << "write header ready2" << std::endl;
    //    std::cout << "writeHeader" << std::endl;
    if (headerFlag) {  // 直接判断bool变量
        return;
    }

    if(fmtCtx == nullptr){
        lastError = "输出上下文为空，无法写入文件头";
        std::cerr << "fmtCtx is nullptr" << std::endl;
        return;
    }

    int ret = avformat_write_header(fmtCtx, nullptr);
    if (ret < 0) {
        const std::string err = avErrorString(ret);
        lastError = "写入文件头失败：" + err;
        std::cerr << "Write Header Fail !" << std::endl;
        printError(ret);
        headerFlag = false;  // 恢复状态以防后续错误
        return;
    }
    headerFlag = true;  // 写入成功后再置位
}

void FFMuxer::writeTrailer() {
    std::lock_guard<std::mutex> lock(mutex);  // 保护尾文件写入状态
    if (trailerFlag) {  // 直接判断bool变量
        return;
    }
    trailerFlag = true;  // 设置状态后再执行写入

    if(fmtCtx == nullptr){
        return;
    }
    int ret = av_write_trailer(fmtCtx);
    if (ret < 0) {
        std::cerr << "Write Trailer Fail !" << std::endl;
        printError(ret);
        trailerFlag = false;  // 恢复状态以防后续错误
    }
}

int FFMuxer::getAStreamIndex() {
    std::lock_guard<std::mutex>lock(mutex);
    return aStreamIndex;
}

int FFMuxer::getVStreamIndex() {
    std::lock_guard<std::mutex>lock(mutex);
    return vStreamIndex;
}

void FFMuxer::close()
{
    writeTrailer();
    std::lock_guard<std::mutex>lock(mutex);
    if(fmtCtx){
        if (fmtCtx->pb) avio_closep(&fmtCtx->pb);
        avformat_free_context(fmtCtx); // 释放输出上下文
        fmtCtx = nullptr;
    }
    url.clear();
    format.clear();

    headerFlag = false;
    trailerFlag = false;
    readyFlag = false;

    aStreamIndex = vStreamIndex = -1;
    streamCount = 0;

    aStream = nullptr;
    vStream = nullptr;

    aCodecCtx = nullptr;
    vCodecCtx = nullptr;

}


