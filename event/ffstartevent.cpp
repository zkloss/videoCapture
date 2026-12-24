#include "ffstartevent.h"
#include <QString>
#include <chrono>
#include <thread>

FFStartEvent::FFStartEvent(FFCaptureContext *captureCtx,
                           std::string const& url_,std::string const& format_)
    :FFEvent (captureCtx)
{
    url = url_;
    format = format_;
}

void FFStartEvent::work()
{
    if(!initEncoder()){
        std::cerr << "start capture failed, url: " << url << ", format: " << format << std::endl;
        if(captureContext && captureContext->capWindow){
            QString reason = QString::fromStdString(muxer->getLastError());
            if(reason.isEmpty()){
                reason = QStringLiteral("初始化录制/推流失败，请检查输出路径或推流地址");
            }
            QMetaObject::invokeMethod(captureContext->capWindow, "onStartFailed", Qt::QueuedConnection,
                                      Q_ARG(QString, reason));
        }
        return;
    }
    startQueue();
    startEncoder();
}

bool FFStartEvent::initEncoder()
{
    std::cout << "=== initEncoder ===" << std::endl;
    std::cout << "url: " << url << std::endl;
    std::cout << "format: " << format << std::endl;

    // 先检查编码器是否存在，避免编码线程静默失败导致录制无画面
    if(avcodec_find_encoder(AV_CODEC_ID_H264) == nullptr){
        muxer->setLastError("当前版本的 FFmpeg 缺少 H.264 编码器，无法录制视频");
        return false;
    }
    if(avcodec_find_encoder(AV_CODEC_ID_AAC) == nullptr){
        muxer->setLastError("当前版本的 FFmpeg 缺少 AAC 编码器，无法录制音频");
        return false;
    }

    //初始化复用线程
    if(!muxer->init(url,format)){
        std::cerr << "muxer init failed" << std::endl;
        return false;
    }
    muxerThread->init(aEncoderPktQueue,vEncoderPktQueue,muxer,aEncoder,vEncoder,captureContext);

    //    std::cout << "muxer init" <<std::endl;
    //初始化编码线程
    aEncoder->init(aEncoderPktQueue);
    aEncoderThread->init(aFilter,aEncoder,muxer,aFilterEncoderFrmQueue);

    //     std::cout << "aEncoder init" <<std::endl;

    vEncoder->init(vEncoderPktQueue);
    vEncoderThread->init(vFilter,vEncoder,muxer,vFilterEncoderFrmQueue);

    //     std::cout << "vEncoder init" <<std::endl;

    std::cout << "=== initEncoder 完成 ===" << std::endl;
    return true;
}

void FFStartEvent::startQueue()
{
    //开启队列
    aEncoderPktQueue->start();
    vEncoderPktQueue->start();

    aFilterEncoderFrmQueue->start();
    vFilterEncoderFrmQueue->start();
}


void FFStartEvent::startEncoder()
{
    // 非 mp4 输出（rtmp/flv、srt/mpegts、rtsp）按直播推流处理
    const bool streaming = (format != "mp4");
    if(vFilterThread){
        vFilterThread->setStreaming(streaming);
    }

    std::cout << "startEncoder" << std::endl;

    // 先启动视频编码器与滤镜线程：首帧送入初始化 NVENC/x264（约数百毫秒），
    // 初始化完成后再同时启动音频与复用线程并放行 60Hz 时钟，保证音视频时长一致。
    vFilterThread->startEncoder();
    vEncoderThread->start();

    // 冷启动时 NVENC / 摄像头驱动初始化可能超过 2 秒，这里留足时间，避免编码器还没就绪就开始写封装头
    for(int i = 0; i < 3000 && !vEncoderThread->isEncoderInitialized(); ++i){
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    //开启音频编码标志与音频编码线程
    aFilterThread->startEncoder();
    aEncoderThread->start();

    std::cout << "aEncoderThread start" << std::endl;

    //开启复用线程
    muxerThread->start();

    std::cout << "muxerThread start" << std::endl;

    // 音视频线程都就绪后放行视频 60Hz 时钟
    vFilterThread->resumeEncoderClock();

    std::cout << "vEncoderThread start" << std::endl;
}


