#include "ffopensourceevent.h"

using namespace FFCaptureContextType;

FFOpenSourceEvent::FFOpenSourceEvent(FFCaptureContext *captureCtx, FFCaptureContextType::demuxerType sourceType_,
                                     std::string const& url_,std::string const& format_)
    :FFEvent (captureCtx)
{

    sourceType = sourceType_;
    url = url_;
    format = format_;
    index = demuxerIndex[sourceType];
}

void FFOpenSourceEvent::work()
{
    init();
    if(!opened){
        std::cerr << "open source failed, type: " << sourceType << ", url: " << url << std::endl;
        return;
    }
    start();

    std::cout << "source type :" << sourceType <<std::endl;
}

void FFOpenSourceEvent::init()
{
    opened = false;
    screenViaDda = false;
    audioViaLoopback = false;

    // 屏幕采集优先走 DXGI Desktop Duplication（60fps 稳定抓屏），
    // 不可用时再回退到原来的 gdigrab 路径。
    if(sourceType == SCREEN && screenCapture != nullptr){
        vDemuxerThread[index]->close();
        vDecoderThread[index]->close();
        if(screenCapture->open(vFrmQueue[index], 60)){
            screenViaDda = true;
            opened = true;
            std::cout << "screen capture: ddagrab (Desktop Duplication, 60fps)" << std::endl;
            return;
        }
        std::cerr << "ddagrab unavailable, fallback to gdigrab: " << screenCapture->getLastError() << std::endl;
    }

    if(sourceType == AUDIO && audioLoopback != nullptr){
        aDemuxerThread[index]->close();
        aDecoderThread[index]->close();
        if(audioLoopback->open(aFrmQueue[index])){
            audioViaLoopback = true;
            opened = true;
            std::cout << "desktop audio: WASAPI loopback" << std::endl;
            return;
        }
        std::cerr << "desktop audio: WASAPI loopback unavailable: "
                  << audioLoopback->getLastError() << ", fallback to dshow" << std::endl;
    }

    if(sourceType == AUDIO || sourceType == MICROPHONE){
        aDemuxerThread[index]->close();
        aDemuxer[index]->init(url,format,aPktQueue[index],nullptr,sourceType);
        AVStream* aStream = aDemuxer[index]->getAStream();
        if(aStream == nullptr){
            notifyOpenFailed();
            return;
        }
        aDemuxerThread[index]->init(aDemuxer[index]);

        aDecoderThread[index]->close();
        aDecoder[index]->init(aStream,aFrmQueue[index]);
        aDecoderThread[index]->init(aDecoder[index],aPktQueue[index]);
    }
    else{
       vDemuxerThread[index]->close();
       vDemuxer[index]->init(url,format,nullptr,vPktQueue[index],sourceType);
       AVStream* vStream = vDemuxer[index]->getVStream();
       if(vStream == nullptr){
           notifyOpenFailed();
           return;
       }
       vDemuxerThread[index]->init(vDemuxer[index]);

       vDecoderThread[index]->close();
       vDecoder[index]->init(vStream,vFrmQueue[index]);
       vDecoderThread[index]->init(vDecoder[index],vPktQueue[index]);
    }

    opened = true;
    std::cout << "init opensource" << std::endl;
}

void FFOpenSourceEvent::notifyOpenFailed()
{
    // 通知界面把对应输入源复选框恢复为未选中状态
    if(capWindow){
        QMetaObject::invokeMethod(capWindow, "onSourceOpenFailed", Qt::QueuedConnection,
                                  Q_ARG(int, sourceType));
    }
}

void FFOpenSourceEvent::start()
{
    if(sourceType == SCREEN && screenViaDda && screenCapture != nullptr){
        vPktQueue[index]->start();
        vFrmQueue[index]->start();
        screenCapture->start();
        vFilterThread->openVideoSource(sourceType);
        std::cout << "start screen capture (ddagrab)" << std::endl;
        return;
    }

    if(sourceType == AUDIO && audioViaLoopback && audioLoopback != nullptr){
        aFrmQueue[index]->start();
        audioLoopback->start();
        aFilterThread->openAudioSource(sourceType);
        std::cout << "start desktop audio capture (WASAPI loopback)" << std::endl;
        return;
    }

    if(sourceType == AUDIO || sourceType == MICROPHONE){
        aDemuxerThread[index]->wakeAllThread();
        aDemuxerThread[index]->start();

        aDecoderThread[index]->wakeAllThread();
        aDecoderThread[index]->start();

        aPktQueue[index]->start();
        aFrmQueue[index]->start();

        aFilterThread->openAudioSource(sourceType);
    }
    else{
       vDemuxerThread[index]->wakeAllThread();
       vDemuxerThread[index]->start();

       vDecoderThread[index]->wakeAllThread();
       vDecoderThread[index]->start();

       vPktQueue[index]->start();
       vFrmQueue[index]->start();

       vFilterThread->openVideoSource(sourceType);
    }

    std::cout << "start opensource "<< std::endl;
}
