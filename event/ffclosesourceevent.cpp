#include "ffclosesourceevent.h"

using namespace FFCaptureContextType;

FFCloseSourceEvent::FFCloseSourceEvent(FFCaptureContext *captureCtx, FFCaptureContextType::demuxerType sourceType_)
    :FFEvent (captureCtx)
{
    index = demuxerIndex[sourceType_];
    sourceType = sourceType_;
}

void FFCloseSourceEvent::work()
{

    close();
    std::cout << "Source Type:" << sourceType<<std::endl;
}

void FFCloseSourceEvent::close()
{
    // 屏幕采集走 DXGI Desktop Duplication 时，需先停止采集线程（队列唤醒后再等待）
    if(sourceType == SCREEN && captureContext != nullptr && captureContext->screenCapture != nullptr
            && captureContext->screenCapture->isOpened()){
        if(vFrmQueue[index]){
            vFrmQueue[index]->wakeAllThread();
        }
        captureContext->screenCapture->stop();
        captureContext->screenCapture->wait();
        captureContext->screenCapture->close();
        if(vPktQueue[index]){
            vPktQueue[index]->close();
        }
        if(vFrmQueue[index]){
            vFrmQueue[index]->close();
        }
        vFilterThread->closeVideoSource(sourceType);
        return;
    }

    // 桌面音频 WASAPI 内录：先停采集线程，再清队列并通知滤镜线程
    if(sourceType == AUDIO && captureContext != nullptr && captureContext->audioLoopback != nullptr
            && captureContext->audioLoopback->isOpened()){
        aFilterThread->closeAudioSource(sourceType);
        if(aFrmQueue[index]){
            aFrmQueue[index]->wakeAllThread();
        }
        captureContext->audioLoopback->stop();
        captureContext->audioLoopback->wait();
        captureContext->audioLoopback->close();
        if(aPktQueue[index]){
            aPktQueue[index]->close();
        }
        if(aFrmQueue[index]){
            aFrmQueue[index]->close();
        }
        return;
    }

    //关闭解复用线程
    //    std::cout << "demuxer type" << demuxer->getType()<< std::endl;

    //关闭解码线程
    if(sourceType == AUDIO || sourceType == MICROPHONE){
        aDemuxerThread[index]->stop();
        aDemuxerThread[index]->wakeAllThread();

        aDemuxerThread[index]->wait();
        aDemuxerThread[index]->close();

        aDecoderThread[index]->stop();
        aDecoderThread[index]->wakeAllThread();
        aDecoderThread[index]->wait();
        aDecoderThread[index]->close();
    }
    else{
       vDemuxerThread[index]->stop();
       vDemuxerThread[index]->wakeAllThread();

       vDemuxerThread[index]->wait();
       vDemuxerThread[index]->close();

       vDecoderThread[index]->stop();
       vDecoderThread[index]->wakeAllThread();
       vDecoderThread[index]->wait();
       vDecoderThread[index]->close();
    }


    //清空对应的队列
    if(sourceType == AUDIO || sourceType == MICROPHONE){
        aPktQueue[index]->close();
        aFrmQueue[index]->close();
    }
    else{
        vPktQueue[index]->close();
        vFrmQueue[index]->close();
    }

    //设置关闭标志
    if(sourceType == AUDIO || sourceType == MICROPHONE){
        aFilterThread->closeAudioSource(sourceType);
    }
    else{
        vFilterThread->closeVideoSource(sourceType);
    }

}


