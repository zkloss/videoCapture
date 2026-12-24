#include "ffvfilterthread.h"
#include <chrono>
#include <thread>
#include"queue/ffvframequeue.h"
#include"filter/ffvfilter.h"
#include"opencv/fffacedetector.h"
#include"ui/ffcapwindow.h"
#include"capture/ffcapturecontext.h"
#include"clock/ffglobalclock.h"
using namespace FFCaptureContextType;
FFVFilterThread::FFVFilterThread()
{
    overlayX = overlayY = 0;
    overlayWidth = overlayHeght = 400;
    overlayPts = 0;
    overlayDts = 0;
    encoderFlag.store(false);

    //for test
    cameraFlag.store(false);
    videoFlag.store(false);
    screenFlag.store(false);
    pauseFlag.store(false);
    streamingMode.store(false);
    encoderClockRunning.store(false);

    pauseTime = 0;
    lastPauseTime= 0;
}

FFVFilterThread::~FFVFilterThread()
{
    if(faceDetector){
        delete faceDetector;
        faceDetector = nullptr;
    }
    if(overlayProcessor){
        delete overlayProcessor;
        overlayProcessor = nullptr;
    }
    if(cameraFrame){
        av_frame_unref(cameraFrame);
        av_frame_free(&cameraFrame);
    }
    if(cameraFrame2){
        av_frame_unref(cameraFrame2);
        av_frame_free(&cameraFrame2);
    }
    if(lastVideoFrame){
        av_frame_unref(lastVideoFrame);
        av_frame_free(&lastVideoFrame);
    }
    if(videoFrame){
        av_frame_unref(videoFrame);
        av_frame_free(&videoFrame);
    }
    if(screenFrame){
        av_frame_unref(screenFrame);
        av_frame_free(&screenFrame);
    }

}

void FFVFilterThread::init(FFVFrameQueue *frmQueue1_, FFVFrameQueue* frmQueue2_,FFVFrameQueue* frmQueue3_,FFVFrameQueue* renderFrmQueue_,
                           FFVFilter *filter_,FFCapWindow* capWindow_)
{
    frmQueue1 = frmQueue1_;
    frmQueue2 = frmQueue2_;
    frmQueue3 = frmQueue3_;
    renderFrmQueue = renderFrmQueue_;

    filter = filter_;
    capWindow = capWindow_;

    faceDetector = new FFFaceDetector();
    faceDetector->init();

    overlayProcessor = new FFOverlayProcessor();
    overlayProcessor->init();
}

void FFVFilterThread::startEncoder()
{
    std::lock_guard<std::mutex> lock(mutex); // 确保与 run() 中的锁一致
    encodeFrameIndex = 0;
    encoderClockRunning.store(false);
    encoderFlag.store(true);
    cond.notify_one();
}

void FFVFilterThread::resumeEncoderClock()
{
    encoderClockRunning.store(true);
}

void FFVFilterThread::setStreaming(bool streaming)
{
    streamingMode.store(streaming);
    if(filter){
        // 让滤镜/编码器时间基与帧率同步切换为直播用 30fps
        filter->setStreaming(streaming);
    }
}

void FFVFilterThread::stopEncoder()
{
    std::lock_guard<std::mutex> lock(mutex); // 确保与 run() 中的锁一致
    encoderFlag.store(false);
    pauseFlag.store(false);
    pauseTime = 0;
    lastPauseTime = 0;
    cond.notify_one();
}

void FFVFilterThread::openVideoSource(int sourceType)
{
    std::lock_guard<std::mutex>lock(mutex);

    //    std::cerr << "open Video Source" << std::endl;
    enum demuxerType type = static_cast<demuxerType>(sourceType);
    switch (type) {
    case SCREEN:
        screenFlag.store(true);
        break;
    case CAMERA:
        cameraFlag.store(true);
        break;
    case VIDEO:
        videoFlag.store(true);
        eofFlag = false;
        lastVideoTime = 0;
        break;
    default:
        break;
    }

    cond.notify_one();
}

void FFVFilterThread::closeVideoSource(int sourceType)
{
    std::lock_guard<std::mutex>lock(mutex);
    enum demuxerType type = static_cast<demuxerType>(sourceType);

    switch (type) {
    case SCREEN:
        screenFlag.store(false);
        break;
    case CAMERA:
        cameraFlag.store(false);
        break;
    case VIDEO:
        videoFlag.store(false);
        eofFlag = false;
        lastVideoTime = 0;
        break;

    default:
        break;
    }

    cond.notify_one();
}

void FFVFilterThread::setWhiteValue(int value)
{
    if(faceDetector){
        faceDetector->setWhiteValue(value);
    }
}

void FFVFilterThread::setSmoothValue(int value)
{
    if(faceDetector){
        faceDetector->setSmoothValue(value);
    }
}

void FFVFilterThread::pauseEncoder()
{
    std::lock_guard<std::mutex>lock(mutex);
    if(pauseFlag.load()){
        pauseTime +=  av_gettime_relative() - lastPauseTime;
        pauseFlag.store(false);
    }
    else{
        pauseFlag.store(true);
        lastPauseTime = av_gettime_relative();
    }
}

bool FFVFilterThread::peekStart()
{
    return encoderFlag.load();
}

void FFVFilterThread::wakeAllThread()
{
    if(frmQueue1){
        frmQueue1->wakeAllThread();
    }

    if(frmQueue2){
        frmQueue2->wakeAllThread();
    }

    if(frmQueue3){
        frmQueue3->wakeAllThread();
    }

    if(renderFrmQueue){
        renderFrmQueue->wakeAllThread();
    }
}

void FFVFilterThread::run()
{
    using Clock = std::chrono::steady_clock;
    auto nextEncodeDeadline = Clock::now();
    bool encodePacingInit = false;
    // 直播模式从 60Hz 屏幕帧中按约 30fps 选取编码帧
    Clock::time_point lastStreamEmit{};
    bool streamEmitInit = false;

    auto releaseFrame = [](AVFrame*& f){
        if(f){
            av_frame_unref(f);
            av_frame_free(&f);
        }
    };

    while(!m_stop){
        bool hasVideo = videoFlag.load();
        bool hasScreen = screenFlag.load();
        bool hasCamera = cameraFlag.load();
        bool hasEncoder = encoderFlag.load();
        bool hasPause = pauseFlag.load();

        if(!hasVideo && !hasScreen && !hasCamera && !hasEncoder){
            std::unique_lock<std::mutex> lock(mutex);
            cond.wait_for(lock,std::chrono::milliseconds(100));
            continue;
        }

        // 释放已关闭输入源保留的最后一帧
        if(!hasScreen && screenFrame){ releaseFrame(screenFrame); }
        if(!hasCamera && cameraFrame2){ releaseFrame(cameraFrame2); }
        if(!hasVideo && lastVideoFrame){ releaseFrame(lastVideoFrame); }

        // 录制/推流：纯屏幕单源时由采集线程按桌面内容更新节拍产出 60fps 帧，
        // 滤镜线程收到即编码，避免两个独立 60Hz 时钟相位抖动造成重复/跳帧。
        // 其他组合（摄像头/视频叠加）仍按 60Hz 固定节奏取最新帧合成。
        const bool encodingTick = hasEncoder && !hasPause;
        const bool contentDriven = encodingTick && hasScreen && !hasCamera && !hasVideo;
        const auto frameInterval = std::chrono::microseconds(streamingMode.load() ? 33333 : 1000000 / 60);
        if(encodingTick && encoderClockRunning.load() && !contentDriven){
            if(!encodePacingInit){
                nextEncodeDeadline = Clock::now();
                encodePacingInit = true;
            }
            auto now = Clock::now();
            if(now < nextEncodeDeadline){
                std::this_thread::sleep_until(nextEncodeDeadline);
                now = Clock::now();
            }
            else if(now - nextEncodeDeadline > std::chrono::milliseconds(150)){
                // 长时间阻塞后重新对齐，避免连续补帧
                nextEncodeDeadline = now;
            }
            nextEncodeDeadline += frameInterval;
        }
        else{
            encodePacingInit = false;
        }

        // 纯预览不再额外定时：采集线程自身按 60Hz 心跳产出帧，阻塞取帧即可保持 60fps 且不空转

        // 屏幕帧：录制时按内容节拍取帧（单源阻塞等待，多源非阻塞取最新），纯预览时阻塞等待
        if(hasScreen){
            AVFrame* fresh = nullptr;
            if(encodingTick){
                if(contentDriven){
                    // 纯屏幕源：阻塞等待采集线程产出的下一帧（采集端已做 60Hz 节拍与重复/跳帧抑制）
                    AVFrame* nf = frmQueue1->dequeue();
                    if(nf && nf->data[0]){
                        fresh = nf;
                    }
                    else if(nf){
                        releaseFrame(nf);
                    }
                }
                else{
                    // 多源合成：按 60Hz 节拍取最新一帧
                    AVFrame* nf = nullptr;
                    if(frmQueue1->tryDequeue(&nf)){
                        if(nf && nf->data[0]){
                            fresh = nf;
                        }
                        else if(nf){
                            releaseFrame(nf);
                        }
                    }
                }
            }
            else{
                AVFrame* f = frmQueue1->dequeue();
                if(f && f->data[0]){
                    fresh = f;
                }
                else if(f){
                    releaseFrame(f);
                }
            }
            bool gotFreshScreen = false;
            if(fresh){
                capWindow->postScreenFrame(av_frame_clone(fresh));
                releaseFrame(screenFrame);
                screenFrame = fresh;
                gotFreshScreen = true;
            }
            // 直播推流：桌面内容 60Hz 输出中按约 30fps 取帧编码，降低码率与解码压力
            if(streamingMode.load() && contentDriven && gotFreshScreen){
                const auto now = Clock::now();
                if(streamEmitInit && (now - lastStreamEmit) < std::chrono::milliseconds(30)){
                    continue;
                }
                lastStreamEmit = now;
                streamEmitInit = true;
            }
        }

        // 摄像头：同样只保留最新帧，再做人脸美颜
        if(hasCamera){
            AVFrame* freshCam = nullptr;
            if(encodingTick){
                AVFrame* nf = nullptr;
                while(frmQueue2->tryDequeue(&nf)){
                    if(nf && nf->data[0]){
                        if(freshCam){ releaseFrame(freshCam); }
                        freshCam = nf;
                    }
                    else if(nf){
                        releaseFrame(nf);
                    }
                }
            }
            else{
                AVFrame* f = frmQueue2->dequeue();
                if(f && f->data[0]){
                    freshCam = f;
                }
                else if(f){
                    releaseFrame(f);
                }
            }
            if(freshCam){
                // detectFace 接管 freshCam 的生命周期（未开启美颜时直接返回原帧，开启时释放原帧并返回新帧）
                AVFrame* processed = faceDetector->detectFace(freshCam);
                if(processed){
                    releaseFrame(cameraFrame2);
                    cameraFrame2 = processed;
                    capWindow->postCameraFrame(av_frame_clone(cameraFrame2));
                }
            }
        }

        // 视频文件：按 33ms 节奏推进
        if(hasVideo && !eofFlag){
            const int64_t now = av_gettime_relative();
            if(lastVideoTime == 0){
                lastVideoTime = now;
                AVFrame* vf = nullptr;
                if(encodingTick){
                    if(!frmQueue3->tryDequeue(&vf)){
                        vf = nullptr;
                    }
                    else if(vf == nullptr || vf->data[0] == nullptr){
                        if(vf){ releaseFrame(vf); }
                        eofFlag = true;
                    }
                }
                else{
                    vf = frmQueue3->dequeue();
                    if(vf == nullptr || vf->data[0] == nullptr){
                        if(vf){ releaseFrame(vf); }
                        eofFlag = true;
                    }
                }
                if(!eofFlag && vf){
                    // 视频文件同样支持美颜；未开启时 detectFace 直接返回原帧
                    AVFrame* processed = faceDetector->detectFace(vf);
                    if(processed){
                        capWindow->postVideoFrame(av_frame_clone(processed));
                        releaseFrame(lastVideoFrame);
                        lastVideoFrame = processed;
                    }
                }
            }
            else if(now - lastVideoTime >= 33000){
                AVFrame* vf = nullptr;
                bool got = false;
                if(encodingTick){
                    got = frmQueue3->tryDequeue(&vf);
                }
                else{
                    vf = frmQueue3->dequeue();
                    got = true;
                }
                if(got){
                    if(vf == nullptr || vf->data[0] == nullptr){
                        if(vf){ releaseFrame(vf); }
                        eofFlag = true;
                        lastVideoTime = 0;
                    }
                    else{
                        AVFrame* processed = faceDetector->detectFace(vf);
                        if(processed){
                            capWindow->postVideoFrame(av_frame_clone(processed));
                            releaseFrame(lastVideoFrame);
                            lastVideoFrame = processed;
                            lastVideoTime = now;
                        }
                    }
                }
            }
        }

        // 首帧已送入编码器完成 NVENC/x264 初始化；等待编码器就绪后再按 60Hz 正式输出，
        // 避免初始化耗掉的时间被压缩进视频时间轴（造成音画时长不一致）
        if(encodingTick && !encoderClockRunning.load() && encodeFrameIndex > 0){
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            continue;
        }

        // 叠加顺序:倒序
        // 只有录制/推流时才需要合成编码画面；纯预览时跳过逐帧缩放/拷贝，避免占满 CPU 导致界面卡顿
        if(encodingTick){
            overlayNumbers = capWindow->getOverlayNumbers();

            int activeCount = 0;
            int singleType = -1;
            AVFrame* singleFrame = nullptr;
            for(int type : overlayNumbers){
                if(type == CAMERA && hasCamera && cameraFrame2){
                    ++activeCount; singleType = CAMERA; singleFrame = cameraFrame2;
                }
                else if(type == SCREEN && hasScreen && screenFrame){
                    ++activeCount; singleType = SCREEN; singleFrame = screenFrame;
                }
                else if(type == VIDEO && hasVideo && lastVideoFrame){
                    ++activeCount; singleType = VIDEO; singleFrame = lastVideoFrame;
                }
            }

            bool composed = false;
            const bool streamingNow = streamingMode.load();
            if(activeCount == 1 && singleFrame != nullptr){
                if(singleType == SCREEN && !streamingNow){
                    // 本地录制：屏幕单源按屏幕原始像素输出，完全不做缩放，保证文字锐利
                    overlayProcessor->setOutputSize(singleFrame->width & ~1, singleFrame->height & ~1);
                }
                else{
                    // 摄像头/视频文件，或直播推流的屏幕源：统一 1920x1080（直播 30fps 时间基，本地多源 60fps）
                    overlayProcessor->setOutputSize(1920, 1080);
                }
                overlayProcessor->setBackgroundFullFrame(av_frame_clone(singleFrame));
                composed = true;
            }
            else if(activeCount > 1){
                // 多路视频：按预览窗口位置叠加画中画（固定 1920x1080 画布）
                overlayProcessor->setOutputSize(1920, 1080);
                for(auto iter = overlayNumbers.rbegin(); iter != overlayNumbers.rend(); ++iter){
                    int type = *iter;
                    if(type == -1) continue;

                    if(type == CAMERA && cameraFrame2 && hasCamera){
                        overlayFrame(av_frame_clone(cameraFrame2), type);
                    }
                    else if(type == SCREEN && screenFrame && hasScreen){
                        overlayFrame(av_frame_clone(screenFrame), type);
                    }
                    else if(type == VIDEO && lastVideoFrame && hasVideo){
                        overlayFrame(av_frame_clone(lastVideoFrame), type);
                    }
                }
                composed = true;
            }

            if(composed){
                // 编码帧：使用连续帧序号作为时间戳（本地录制 1/60，直播 1/30），保证恒定帧率、无跳变
                std::lock_guard<std::mutex> lock(mutex);
                const bool canSend = encoderClockRunning.load() || encodeFrameIndex == 0;
                if(canSend){
                    AVFrame* encodeFrame = overlayProcessor->getOverlayFrame();
                    if(encodeFrame){
                        const int64_t pts = encodeFrameIndex++;
                        encodeFrame->pts = pts;
                        encodeFrame->pkt_dts = pts;
                        filter->sendEncodeFrame(encodeFrame);
                    }
                }
                overlayProcessor->resetBackground();
            }
        }
    }
}

void FFVFilterThread::overlayFrame(AVFrame *frame,int type){
    if (frame) {
        capWindow->getOverlayPos(&overlayX, &overlayY, &overlayWidth, &overlayHeght, type);
        overlayProcessor->sendOverlayImage(av_frame_clone(frame), overlayX, overlayY, overlayWidth, overlayHeght);
        av_frame_free(&frame);
    }
}


