#-------------------------------------------------
QT       += core gui multimedia websockets

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets
greaterThan(QT_MAJOR_VERSION, 5): QT += opengl openglwidgets

TARGET = videoCapture
TEMPLATE = app

win32: RC_ICONS += image/icon.ico

DEFINES += QT_DEPRECATED_WARNINGS



CONFIG += c++17

win32: DEFINES += APP_DATA_DIR=\\\"$$PWD/3rdparty/data\\\"

SOURCES += \
    main.cpp \
    ui/ffcapwindow.cpp \
    queue/ffaframequeue.cpp \
    queue/ffapacketqueue.cpp \
    queue/ffvframequeue.cpp \
    queue/ffvpacketqueue.cpp \
    resampler/ffaresampler.cpp \
    resampler/ffvresampler.cpp \
    decoder/ffadecoder.cpp \
    decoder/ffvdecoder.cpp \
    encoder/ffaencoder.cpp \
    encoder/ffvencoder.cpp \
    demuxer/ffdemuxer.cpp \
    opengl/ffglrenderwidget.cpp\
    thread/ffadecoderthread.cpp\
    thread/ffvdecoderthread.cpp\
    thread/ffdemuxerthread.cpp \
    thread/ffthreadpool.cpp \
    thread/ffthread.cpp\
    event/ffevent.cpp \
    event/ffeventloop.cpp \
    queue/ffeventqueue.cpp \
    render/ffvrender.cpp \
    timer/fftimer.cpp \
    muxer/ffmuxer.cpp \
    thread/ffaencoderthread.cpp \
    thread/ffvencoderthread.cpp \
    thread/ffmuxerthread.cpp \
    filter/ffafilter.cpp \
    filter/ffvfilter.cpp \
    thread/ffvfilterthread.cpp \
    thread/ffafilterthread.cpp \
    ui/ffcapheaderwidget.cpp \
    opencv/fffacedetector.cpp \
    ui/ffrenderwidget.cpp \
    ui/ffcountdownoverlay.cpp \
    ui/ffrecordtoolbar.cpp \
    ui/ffwarmslider.cpp \
    ui/ffwarmcheckbox.cpp \
    ui/ffclickfx.cpp \
    ui/ffthemedialog.cpp \
    opencv/ffoverlayprocessor.cpp \
    opencv/ffvideoadapter.cpp \
    clock/ffglobalclock.cpp \
    event/ffstartevent.cpp \
    capture/ffcapturecontext.cpp \
    event/ffpauseevent.cpp \
    event/ffopensourceevent.cpp \
    thread/ffopensourcethread.cpp \
    event/ffclosesourceevent.cpp \
    event/ffstopevent.cpp \
    event/ffcaptureprocessevent.cpp \
    event/ffbeautyevent.cpp \
    event/ffvolumeevent.cpp \
    capture/ffcaptureutil.cpp \
    capture/ffscreencapture.cpp \
    capture/ffaudioloopback.cpp \
    meeting/ffmeetingclient.cpp \
    ui/ffmeetingpanel.cpp \
    ui/ffmeetingwindow.cpp


HEADERS += \
    ui/ffcapwindow.h \
    ui/ffcountdownoverlay.h \
    ui/ffrecordtoolbar.h \
    ui/ffwarmslider.h \
    ui/ffwarmcheckbox.h \
    ui/ffclickfx.h \
    ui/ffthemedialog.h \
    queue/ffaframequeue.h \
    queue/ffapacketqueue.h \
    queue/ffvframequeue.h \
    queue/ffvpacketqueue.h \
    resampler/ffaresampler.h \
    resampler/ffvresampler.h \
    decoder/ffadecoder.h \
    decoder/ffvdecoder.h \
    encoder/ffaencoder.h \
    demuxer/ffdemuxer.h \
    opengl/ffglrenderwidget.h \
    thread/ffadecoderthread.h \
    thread/ffvdecoderthread.h \
    thread/ffdemuxerthread.h \
    thread/ffthreadpool.h \
    thread/ffthread.h\
    event/ffevent.h \
    event/ffeventloop.h \
    queue/ffeventqueue.h \
    render/ffvrender.h \
    timer/fftimer.h \
    muxer/ffmuxer.h \
    thread/ffaencoderthread.h \
    thread/ffvencoderthread.h \
    thread/ffmuxerthread.h \
    filter/ffafilter.h \
    filter/ffvfilter.h \
    thread/ffvfilterthread.h \
    thread/ffafilterthread.h \
    ui/ffcapheaderwidget.h \
    opencv/fffacedetector.h \
    ui/ffrenderwidget.h \
    opencv/ffoverlayprocessor.h \
    opencv/ffvideoadapter.h \
    clock/ffglobalclock.h \
    capture/ffcapturecontext.h \
    event/ffstartevent.h \
    event/ffpauseevent.h \
    event/ffopensourceevent.h \
    thread/ffopensourcethread.h \
    event/ffclosesourceevent.h \
    event/ffstopevent.h \
    event/ffcaptureprocessevent.h \
    event/ffbeautyevent.h \
    event/ffvolumeevent.h \
    capture/ffcaptureutil.h \
    capture/ffscreencapture.h \
    capture/ffaudioloopback.h \
    meeting/ffmeetingclient.h \
    ui/ffmeetingpanel.h \
    ui/ffmeetingwindow.h



FORMS += \
        ui/ffcapwindow.ui \


  LIBS+= \
    -L$$PWD\3rdparty\ffmpeg-amf\lib

    LIBS += -L$$PWD\3rdparty\opencv\lib
    LIBS += -lopencv_core455 \
            -lopencv_imgproc455 \
            -lopencv_imgcodecs455 \
            -lopencv_objdetect455


    LIBS+= \
        -lavcodec \
        -lavdevice \
        -lavfilter \
        -lavformat  \
        -lavutil \
        -lswresample \
        -lswscale \

    LIBS += -lOpengl32 \
              -lglu32
    win32: LIBS += -ld3d11 -ldxgi -lole32

INCLUDEPATH += $$PWD/3rdparty/opencv/include
INCLUDEPATH += $$PWD/3rdparty/ffmpeg-amf/include

win32 {
    CONFIG(debug, debug|release): DLL_DEST = $$OUT_PWD/debug
    else: DLL_DEST = $$OUT_PWD/release
    QMAKE_POST_LINK += $$QMAKE_COPY $$shell_path($$PWD/3rdparty/ffmpeg-amf/bin/*.dll) $$shell_path($$DLL_DEST) $$escape_expand(\\n\\t)
    QMAKE_POST_LINK += $$QMAKE_COPY $$shell_path($$PWD/3rdparty/opencv/bin/*.dll) $$shell_path($$DLL_DEST)
}

qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target

RESOURCES += \
    image.qrc



