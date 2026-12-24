#include "ffvmuxerthread.h"
#include"muxer/ffmuxer.h"
#include"queue/ffvpacketqueue.h"
#include"encoder/ffvencoder.h"
#include"queue/ffpacket.h"

FFVMuxerThread::FFVMuxerThread()
{

}

FFVMuxerThread::~FFVMuxerThread()
{

}

void FFVMuxerThread::init(FFVPacketQueue *pktQueue_, FFMuxer *muxer_)
{
    pktQueue = pktQueue_;
    muxer = muxer_;
}

void FFVMuxerThread::run()
{
    bool write[2] = {false,false};

    auto processPacket = [&](FFPacket* pkt){
        AVPacket* packet = &pkt->packet;
        if(packet->data == nullptr){
            av_packet_unref(packet);
            av_freep(&pkt);
            return;
        }

        if(!write[0]){
            muxer->writeHeader();
            if(!muxer->isHeaderWritten()){
                std::cerr << "write header failed: " << muxer->getLastError() << std::endl;
                av_packet_unref(packet);
                av_freep(&pkt);
                m_stop = true;
                return;
            }
            write[0] = true;
        }

        int ret = muxer->mux(packet);
        if(ret < 0){
            m_stop = true;
        }
        write[1] = true;
        av_packet_unref(packet);
        av_freep(&pkt);
    };

    while(!m_stop){
        FFPacket* pkt = pktQueue->dequeue();
        if(pkt == nullptr){
            continue;
        }
        processPacket(pkt);
    }

    // 线程停止（编码器已 flush）：把队列中剩余的数据包排空后再写文件尾
    FFPacket* pkt = nullptr;
    int drained = 0;
    while(pktQueue->tryDequeue(&pkt)){
        if(pkt == nullptr){
            continue;
        }
        ++drained;
        processPacket(pkt);
    }

    if(write[0] && write[1]){
        muxer->writeTrailer();
    }
}
