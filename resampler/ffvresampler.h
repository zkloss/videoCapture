#ifndef FFVRESAMPLER_H
#define FFVRESAMPLER_H

extern "C"{
#include"libavformat/avformat.h"
#include"libswscale/swscale.h"
#include"libavutil/imgutils.h"
#include"libavutil/buffer.h"
}

class FFVideoPars;
class FFVResampler
{
public:
    FFVResampler();
    ~FFVResampler();

    void init(FFVideoPars* srcPars_, FFVideoPars* dstPars_);
    void resample(AVFrame* srcFrame,AVFrame** dstFrame);
private:
    AVFrame* allocFrame(FFVideoPars* vPars,AVFrame* srcFrame);
    void initSws();
    void printError(int ret);

private:
    SwsContext* swsCtx = nullptr;
    FFVideoPars* srcPars = nullptr;
    FFVideoPars* dstPars = nullptr;
    // 每帧独立的引用计数缓冲池：避免多帧共享同一块内存导致画面撕裂/串帧
    AVBufferPool* framePool = nullptr;
    int frameBufSize = 0;
    int frameAlign = 32;

};

#endif // FFVRESAMPLER_H
