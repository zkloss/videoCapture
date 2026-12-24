#include "ffvencoder.h"
#include"queue/ffvframequeue.h"
#include"queue/ffvpacketqueue.h"
#include<thread>
#include<algorithm>

FFVEncoder::FFVEncoder()
{

}

FFVEncoder::~FFVEncoder()
{
    close();

}

void FFVEncoder::init(FFVPacketQueue *pktQueue_){
    pktQueue = pktQueue_;
}

void FFVEncoder::close()
{
    std::lock_guard<std::mutex>lock(mutex);
    if(codecCtx){
        avcodec_free_context(&codecCtx);
        codecCtx = nullptr;
    }
    if(vPars){
        delete vPars;
        vPars = nullptr;
    }

    lastPts = -1;

}

void FFVEncoder::wakeAllThread()
{
    if(pktQueue){
        pktQueue->wakeAllThread();
    }
}

void FFVEncoder::setStreaming(bool streaming_)
{
    streaming = streaming_;
}

void FFVEncoder::initVideo(AVFrame *frame,AVRational fps)
{
    std::lock_guard<std::mutex>lock(mutex);
    vPars = new FFVEncoderPars();
    vPars->biteRate = 8 * 1024 * 1024; //8M
    vPars->width = frame->width;
    vPars->height = frame->height;
    vPars->videoFmt = AV_PIX_FMT_YUV420P;
    vPars->frameRate = fps;

    auto tryOpen = [this](const AVCodec* codec, bool hardware) -> bool {
        if(codec == nullptr){
            return false;
        }
        codecCtx = avcodec_alloc_context3(codec);
        if(codecCtx == nullptr){
            std::cerr << "Alloc CodecCtx Fail !" << std::endl;
            return false;
        }

        codecCtx->width = vPars->width;
        codecCtx->height = vPars->height;
        codecCtx->framerate = vPars->frameRate;
        codecCtx->time_base = AVRational{vPars->frameRate.den, vPars->frameRate.num};
        codecCtx->pix_fmt = vPars->videoFmt;
        codecCtx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER; //不设置就没有封面
        codecCtx->bit_rate = 0;
        codecCtx->rc_max_rate = 0;
        codecCtx->rc_buffer_size = 0;
        codecCtx->max_b_frames = 0;  // 禁用B帧，低延迟且停止时无需大量冲刷
        if(streaming){
            codecCtx->gop_size = 30;    // 直播 30fps 下每 1 秒一个关键帧，匹配 HLS 1 秒切片
            codecCtx->keyint_min = 30;
        }
        else{
            codecCtx->gop_size = 120;   // 本地录制：60fps 下 2 秒关键帧间隔
            codecCtx->keyint_min = 60;
        }

        AVDictionary* codec_options = nullptr;
        if(hardware){
            if(streaming){
                // 直播推流：1080p30 / 1.8Mbps CBR，在约 3Mbps 公网带宽内尽量保留文字清晰度
                codecCtx->bit_rate = 1800 * 1000;
                codecCtx->rc_max_rate = 1800 * 1000;
                codecCtx->rc_buffer_size = 1800 * 1000;
                av_dict_set(&codec_options, "profile", "high", 0);
                av_dict_set(&codec_options, "preset", "p4", 0);
                av_dict_set(&codec_options, "tune", "hq", 0);
                av_dict_set(&codec_options, "rc", "cbr", 0);
                av_dict_set(&codec_options, "multipass", "disabled", 0);
                av_dict_set(&codec_options, "spatial-aq", "1", 0);
                av_dict_set(&codec_options, "aq-strength", "8", 0);
                av_dict_set(&codec_options, "temporal-aq", "1", 0);
            }
            else{
                // 本地录制 4K 级 60fps：High Profile + p5 + VBR(CQ16) + 峰值码率限制
                codecCtx->bit_rate = 0;
                codecCtx->rc_max_rate = 40 * 1000 * 1000;
                codecCtx->rc_buffer_size = 80 * 1000 * 1000;
                av_dict_set(&codec_options, "profile", "high", 0);
                av_dict_set(&codec_options, "preset", "p5", 0);
                av_dict_set(&codec_options, "tune", "hq", 0);
                av_dict_set(&codec_options, "rc", "vbr", 0);
                av_dict_set(&codec_options, "cq", "16", 0);
                av_dict_set(&codec_options, "multipass", "qres", 0);
                av_dict_set(&codec_options, "spatial-aq", "0", 0);
                av_dict_set(&codec_options, "temporal-aq", "1", 0);
            }
        }
        else{
            // 软件编码回退：优先保证 60fps 实时性
            unsigned hw = std::thread::hardware_concurrency();
            codecCtx->thread_count = static_cast<int>(hw == 0 ? 4 : std::max(4u, std::min(8u, hw / 2)));
            av_dict_set(&codec_options, "profile", "high", 0);
            if(streaming){
                codecCtx->bit_rate = 1800 * 1000;
                codecCtx->rc_max_rate = 1800 * 1000;
                codecCtx->rc_buffer_size = 3600 * 1000;
                av_dict_set(&codec_options, "preset", "superfast", 0);
                av_dict_set(&codec_options, "tune", "zerolatency", 0);
            }
            else{
                av_dict_set(&codec_options, "preset", "superfast", 0);
                av_dict_set(&codec_options, "crf", "17", 0);
                av_dict_set(&codec_options, "rc-lookahead", "10", 0);
            }
        }

        int ret = avcodec_open2(codecCtx, codec, &codec_options);
        av_dict_free(&codec_options);
        if(ret < 0){
            printError(ret);
            avcodec_free_context(&codecCtx);
            codecCtx = nullptr;
            return false;
        }
        std::cerr << "video encoder: " << codec->name << (hardware ? " (hardware)" : " (software)") << std::endl;
        return true;
    };

    // 优先使用 NVIDIA NVENC；不可用时回退 libx264
    if(tryOpen(avcodec_find_encoder_by_name("h264_nvenc"), true)){
        return;
    }
    if(tryOpen(avcodec_find_encoder(AV_CODEC_ID_H264), false)){
        return;
    }
    std::cerr << "Find/Open H264 Codec Fail !" << std::endl;
}

int FFVEncoder::encode(AVFrame *frame, int streamIndex, int64_t pts, AVRational timeBase)
{
    std::lock_guard<std::mutex>lock(mutex);

    if(frame == nullptr || codecCtx == nullptr) {
        std::cout << "nullptr" << std::endl;
        return 0;
    }

    pts = av_rescale_q(pts,timeBase,codecCtx->time_base);
    if(pts <= lastPts){ //修正
        pts = lastPts + 1;
    }
    lastPts = pts;

//    std::cout<<"rescale pts:"<<pts<<std::endl;
    frame->pts = pts;


    int ret = avcodec_send_frame(codecCtx,frame);
    if(ret < 0){
        printError(ret);
        return -1;
    }


    while(1){
        AVPacket* pkt = av_packet_alloc();
        ret = avcodec_receive_packet(codecCtx,pkt);
        if(ret == AVERROR(EAGAIN)){
            av_packet_free(&pkt);

            //            std::cerr<<"Encode Video AVERROR(EAGAIN)" << std::endl;
            break;
        }
        else if(ret == AVERROR_EOF){
            std::cout << "Encode Video EOF !" << std::endl;
            av_packet_free(&pkt);
            break;
        }
        else if(ret < 0){
            //            std::cerr << "Encode Video Frame Fail !" << std::endl;
            printError(ret);
            av_packet_free(&pkt);
            av_frame_unref(frame);
            av_frame_free(&frame);
            return -1;
        }
        else{
            pkt->stream_index = streamIndex;
//            std::cerr<<"enqueue pkt !"<<std::endl;
            //            std::cout<<"video packet pts:"<<pkt->pts<<std::endl;
            //            std::cout<<"video packet dts:"<<pkt->dts<<std::endl;
            //            std::cout<<"video packet duration:"<<pkt->duration<<std::endl;
            pktQueue->enqueue(pkt);
            av_packet_free(&pkt);
        }
    }


    return 0;
}

int FFVEncoder::flush(int streamIndex)
{
    std::lock_guard<std::mutex> lock(mutex);
    if(codecCtx == nullptr || pktQueue == nullptr){
        return 0;
    }

    int ret = avcodec_send_frame(codecCtx, nullptr);
    if(ret < 0 && ret != AVERROR_EOF){
        printError(ret);
        return -1;
    }

    while(true){
        AVPacket* pkt = av_packet_alloc();
        if(pkt == nullptr){
            break;
        }
        ret = avcodec_receive_packet(codecCtx, pkt);
        if(ret == AVERROR(EAGAIN) || ret == AVERROR_EOF){
            av_packet_free(&pkt);
            break;
        }
        if(ret < 0){
            printError(ret);
            av_packet_free(&pkt);
            break;
        }
        pkt->stream_index = streamIndex;
        pktQueue->enqueue(pkt);
        av_packet_free(&pkt);
    }
    return 0;
}

AVCodecContext *FFVEncoder::getCodecCtx()
{
//    std::lock_guard<std::mutex>lock(mutex);
    return codecCtx;
}

FFVEncoderPars *FFVEncoder::getEncoderPars()
{
//    std::lock_guard<std::mutex>lock(mutex);
    return vPars;
}

void FFVEncoder::printError(int ret)
{
    char errorBuffer[AV_ERROR_MAX_STRING_SIZE];
    int res = av_strerror(ret,errorBuffer,sizeof errorBuffer);
    if(res < 0){
        std::cerr << "Unknow Error!" << std::endl;
    }
    else{
        std::cerr << "Error:" << errorBuffer << std::endl;
    }
}
