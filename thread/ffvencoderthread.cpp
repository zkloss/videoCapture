#include "ffvencoderthread.h"
#include"queue/ffvframequeue.h"
#include"queue/ffvpacketqueue.h"
#include"encoder/ffvencoder.h"
#include"muxer/ffmuxer.h"
#include"decoder/ffvdecoder.h"
#include"clock/ffglobalclock.h"
#include"filter/ffvfilter.h"
FFVEncoderThread::FFVEncoderThread()
{

}

FFVEncoderThread::~FFVEncoderThread()
{
}

void FFVEncoderThread::init(FFVFilter* vFilter_,FFVEncoder*vEncoder_,FFMuxer *muxer_,FFVFrameQueue *frmQueue_)
{
    vFilter = vFilter_;
    vEncoder = vEncoder_;
    muxer = muxer_;
    frmQueue = frmQueue_;
}

void FFVEncoderThread::wakeAllThread()
{
    if(frmQueue){
        frmQueue->wakeAllThread();
    }
    // 注意：停止时不能唤醒输出包队列（置其停止标志），否则 flush 的尾部帧会被丢弃
}

void FFVEncoderThread::close()
{
    if(vEncoder){
        vEncoder->close();
    }

    firstFrame = true;
    firstFramePts = 0;
    encoderInitialized.store(false);

    streamIndex = -1;

}

void FFVEncoderThread::run()
{

    while(!m_stop){

//        std::cout << "vEncoder Thread run " << std::endl;
        AVFrame* frame = frmQueue->dequeue();
        if(frame == nullptr){
//            m_stop = true;
//            break;
            // 不要直接停止，短暂等待一下
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;  // 继续循环而不是退出
        }
        if(streamIndex == -1){
            initEncoder(frame);
        }

        if(firstFrame){
            firstFramePts = frame->pts;
            firstFrame = false;
        }
        // 直接传递滤镜线程生成的连续帧序号（1/60 秒时间基），保证 60fps 恒定帧率且与音频起点对齐
        vEncoder->encode(frame, streamIndex, frame->pts, timeBase);


        av_frame_unref(frame);
        av_frame_free(&frame);
    }

    // 线程停止：把编码器内部缓存的滞后帧冲刷进队列，再由 muxer 线程写出
    if(vEncoder && streamIndex != -1){
        vEncoder->flush(streamIndex);
    }
}
void FFVEncoderThread::initEncoder(AVFrame*frame)
{
    frameRate = vFilter->getFrameRate();
//    frameRate = {30,1};
    timeBase = vFilter->getTimeBase();
//    timeBase ={1,10000000};

    vEncoder->setStreaming(muxer && muxer->isNetworkOutput());
    vEncoder->initVideo(frame,frameRate);

    muxer->addStream(vEncoder->getCodecCtx());
    streamIndex = muxer->getVStreamIndex();
    encoderInitialized.store(true);
}
