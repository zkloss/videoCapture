#include"queue/ffeventqueue.h"
#include"thread/ffthreadpool.h"
#include"ffeventloop.h"
#include"ffevent.h"
#include<exception>

void FFEventLoop::start() {
    m_stop = false;
    loopThread = std::thread(&FFEventLoop::work,this);
}

void FFEventLoop::stop()
{
    m_stop = true;

}

void FFEventLoop::wait()
{
    if(loopThread.joinable()){
        loopThread.join();
    }
}

void FFEventLoop::wakeAllThread()
{
    if(evQueue){
        evQueue->wakeAllThread();
    }
}


void FFEventLoop::work()
{
    while(!m_stop) {
        FFEvent* event = evQueue->dequeue();
        if(event == nullptr){
            continue;
        }

        // 事件按入队顺序串行执行：开始/暂停/停止/打开关闭输入源会操作同一套
        // 解复用、编解码与封装资源，并发执行会产生竞态，导致启动失败或崩溃
        std::cout<<"run task"<<std::endl;
        try{
            event->work();
        }
        catch(const std::exception& e){
            std::cerr << "event work exception: " << e.what() << std::endl;
        }
        catch(...){
            std::cerr << "event work unknown exception" << std::endl;
        }
        delete event;
    }
}



FFEventLoop::FFEventLoop()
    :m_stop(true)
{

}

FFEventLoop::~FFEventLoop()
{
    stop();
    if(threPool){
        delete threPool;
        threPool = nullptr;
    }
}

void FFEventLoop::init(FFEventQueue *evQueue_, FFThreadPool *threPool_)
{
    evQueue = evQueue_;
    threPool = threPool_;
}
