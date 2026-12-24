#include "ffmuxerthread.h"
#include"muxer/ffmuxer.h"
#include"queue/ffapacketqueue.h"
#include"queue/ffvpacketqueue.h"
#include"encoder/ffaencoder.h"
#include"encoder/ffvencoder.h"
#include"queue/ffpacket.h"
#include"event/ffcaptureprocessevent.h"
#include"queue/ffeventqueue.h"

#define CAPTURE_TIME 60

FFMuxerThread::FFMuxerThread()
{
    vTimeBase = {-1, -1};
    aTimeBase = {-1 ,-1};
}

FFMuxerThread::~FFMuxerThread()
{

}

void FFMuxerThread::init(FFAPacketQueue *aPktQueue_, FFVPacketQueue *vPktQueue_, FFMuxer *muxer_, FFAEncoder *aEncoder_, FFVEncoder *vEncoder_
                         ,FFCaptureContext* captureCtx_)
{
    aPktQueue = aPktQueue_;
    vPktQueue = vPktQueue_;

    aEncoder = aEncoder_;
    vEncoder = vEncoder_;

    muxer = muxer_;

    captureCtx = captureCtx_;
}

void FFMuxerThread::close()
{
    if(muxer){
        muxer->close();
    }

    aTimeBase = {-1 ,-1};
    vTimeBase = {-1, -1};

    aEncoder = nullptr;
    vEncoder = nullptr;

    lastProcessTime = 0;
}

void FFMuxerThread::wakeAllThread()
{
    if(vPktQueue){
        vPktQueue->wakeAllThread();
    }
    if(aPktQueue){
        aPktQueue->wakeAllThread();
    }
}

void FFMuxerThread::run() {
    // 先写入封装头；两路编码流注册最多等待 3 秒
    muxer->writeHeader();
    if(!muxer->isHeaderWritten()){
        std::cerr << "write header failed: " << muxer->getLastError() << std::endl;
        return;
    }

    auto freePacket = [](FFPacket*& pkt){
        if(pkt){
            av_packet_unref(&pkt->packet);
            av_freep(&pkt);
            pkt = nullptr;
        }
    };

    auto muxPacket = [&](AVPacket* packet) -> int {
        if(packet == nullptr || packet->data == nullptr){
            return 0;
        }
        int ret = muxer->mux(packet);
        if(ret < 0){
            std::cerr << "Mux Packet Fail !" << std::endl;
        }
        return ret;
    };

    FFPacket* audioPkt = nullptr;
    FFPacket* videoPkt = nullptr;
    bool audioNeed = true;
    bool videoNeed = true;
    double audioPtsSec = 0;
    double videoPtsSec = 0;

    while(!m_stop){
        // 轮询两路队列，避免某一路暂时无包时阻塞另一路的写出
        if(audioNeed && aPktQueue->peekQueue() != nullptr){
            audioPkt = aPktQueue->dequeue();
            if(audioPkt != nullptr){
                if(aTimeBase.den == -1 && aTimeBase.num == -1){
                    aTimeBase = aEncoder->getCodecCtx()->time_base;
                }
                audioPtsSec = audioPkt->packet.pts * av_q2d(aTimeBase);
                audioNeed = false;
            }
        }
        if(videoNeed && vPktQueue->peekQueue() != nullptr){
            videoPkt = vPktQueue->dequeue();
            if(videoPkt != nullptr){
                if(vTimeBase.den == -1 && vTimeBase.num == -1){
                    vTimeBase = vEncoder->getCodecCtx()->time_base;
                }
                videoPtsSec = videoPkt->packet.pts * av_q2d(vTimeBase);
                videoNeed = false;
            }
        }

        if(audioNeed && videoNeed){
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            continue;
        }

        AVPacket* packet = nullptr;
        bool isAudio = false;
        if(!audioNeed && !videoNeed){
            if(audioPtsSec <= videoPtsSec){
                packet = &audioPkt->packet;
                isAudio = true;
            }
            else{
                packet = &videoPkt->packet;
            }
        }
        else if(!audioNeed){
            packet = &audioPkt->packet;
            isAudio = true;
        }
        else{
            packet = &videoPkt->packet;
        }

        int ret = muxPacket(packet);
        if(ret < 0){
            freePacket(audioPkt);
            freePacket(videoPkt);
            m_stop = true;
            break;
        }

        if(isAudio){
            sendCaptureProcessEvent(audioPtsSec);
            freePacket(audioPkt);
            audioNeed = true;
        }
        else{
            sendCaptureProcessEvent(videoPtsSec);
            freePacket(videoPkt);
            videoNeed = true;
        }
    }

    // 停止录制：先把当前持有的包写出，再排空两路队列中已 flush 的残留数据包
    if(audioPkt || videoPkt){
        if(audioPkt && videoPkt){
            if(audioPtsSec <= videoPtsSec){
                muxPacket(&audioPkt->packet);
                freePacket(audioPkt);
                muxPacket(&videoPkt->packet);
                freePacket(videoPkt);
            }
            else{
                muxPacket(&videoPkt->packet);
                freePacket(videoPkt);
                muxPacket(&audioPkt->packet);
                freePacket(audioPkt);
            }
        }
        else if(audioPkt){
            muxPacket(&audioPkt->packet);
            freePacket(audioPkt);
        }
        else{
            muxPacket(&videoPkt->packet);
            freePacket(videoPkt);
        }
    }

    FFPacket* pkt = nullptr;
    while(aPktQueue->tryDequeue(&pkt)){
        if(pkt){
            muxPacket(&pkt->packet);
            freePacket(pkt);
        }
    }
    while(vPktQueue->tryDequeue(&pkt)){
        if(pkt){
            muxPacket(&pkt->packet);
            freePacket(pkt);
        }
    }

    // 写入文件尾部
    muxer->writeTrailer();
}

void FFMuxerThread::sendCaptureProcessEvent(double seconds)
{
    if(seconds - lastProcessTime > 1.0){
        FFEvent* captureProcessEv = new FFCaptureProcessEvent(captureCtx,static_cast<int64_t>(seconds));
        FFEventQueue::getInstance().enqueue(captureProcessEv);

        lastProcessTime = seconds;
    }
}


