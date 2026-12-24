#include "ffcapwindow.h"
#include "ui_ffcapwindow.h"
#include "ui/ffcountdownoverlay.h"
#include "ui/ffrecordtoolbar.h"
#include "ui/ffclickfx.h"
#include "ui/ffthemedialog.h"
#include "ui/ffmeetingpanel.h"
#include "ui/ffmeetingwindow.h"
#include "meeting/ffmeetingclient.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include "filter/ffvfilter.h"
#include"capture/ffcapturecontext.h"
#include"ffrenderwidget.h"
#include"render/ffvrender.h"
#include"event/ffstartevent.h"
#include"queue/ffeventqueue.h"
#include"event/ffpauseevent.h"
#include"event/ffopensourceevent.h"
#include"event/ffclosesourceevent.h"
#include"event/ffstopevent.h"
#include"thread/ffopensourcethread.h"
#include"event/ffbeautyevent.h"
#include"event/ffvolumeevent.h"
#include"capture/ffcaptureutil.h"
#include"muxer/ffmuxer.h"
#include<QDir>
#include<QScreen>
#include<QGuiApplication>
#include<QApplication>
#include<QStandardPaths>
#include<QComboBox>
#include<QSignalBlocker>
#include<QStyle>
#include<QFileInfo>
#include<QIcon>
#include<QStringList>
#include<QFrame>
#include<QLabel>
#include<QEvent>
#include<QtMath>
#include<QWindow>
#include<QRandomGenerator>
#include<QUrl>
#include<QClipboard>
#include<QPushButton>
#include<QTimer>
#include<QEventLoop>
#include<QElapsedTimer>
#ifdef Q_OS_WIN
#include<windows.h>
#endif

using namespace FFCaptureContextType;

namespace {

// 打开独立会议模块时的等待遮罩：首次创建会议窗口需要加载 QtMultimedia / 界面组件，可能耗时数秒
class FFMeetingLaunchOverlay : public QWidget
{
public:
    explicit FFMeetingLaunchOverlay(QWidget* parent = nullptr) : QWidget(parent)
    {
        setCursor(Qt::BusyCursor);
        timer.setInterval(33);
        connect(&timer, &QTimer::timeout, this, [this](){
            update();
        });
    }
    void startOverlay()
    {
        elapsed.start();
        timer.start();
        show();
        raise();
        update();
    }
    void stopOverlay()
    {
        timer.stop();
        hide();
    }
    qint64 elapsedMs() const
    {
        return elapsed.isValid() ? elapsed.elapsed() : 0;
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.fillRect(rect(), QColor(30, 24, 18, 125));

        const int cardW = qMin(460, qMax(320, width() - 80));
        const int cardH = 156;
        const QRect card((width() - cardW) / 2, (height() - cardH) / 2, cardW, cardH);

        p.setPen(Qt::NoPen);
        p.setBrush(QColor(43, 33, 24, 80));
        p.drawRoundedRect(card.translated(6, 8), 18, 18);
        p.setBrush(QColor("#FFFDF8"));
        p.setPen(QPen(QColor("#2B2118"), 2));
        p.drawRoundedRect(card, 18, 18);

        // 转圈
        const QRectF spinner(card.x() + 28, card.y() + 32, 38, 38);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor("#EFE4D3"), 5));
        p.drawEllipse(spinner);
        p.setPen(QPen(QColor("#E8632A"), 5, Qt::SolidLine, Qt::RoundCap));
        const qreal ms = elapsed.isValid() ? static_cast<qreal>(elapsed.elapsed()) : 0.0;
        const int angle = static_cast<int>(ms * 0.32) % 360;
        p.drawArc(spinner.adjusted(2.5, 2.5, -2.5, -2.5), angle * 16, 110 * 16);

        QFont titleFont = font();
        titleFont.setPointSize(13);
        titleFont.setBold(true);
        p.setFont(titleFont);
        p.setPen(QColor("#2B2118"));
        p.drawText(QRect(card.x() + 82, card.y() + 28, card.width() - 108, 30),
                   Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("正在打开远程会议…"));

        QFont subFont = font();
        subFont.setPointSize(9);
        p.setFont(subFont);
        p.setPen(QColor("#6B6257"));
        p.drawText(QRect(card.x() + 82, card.y() + 58, card.width() - 108, 42),
                   Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                   QStringLiteral("首次打开需要加载会议组件，请稍候几秒"));

        // 来回移动的橙色进度条
        const QRectF bar(card.x() + 28, card.bottom() - 32, card.width() - 56, 8);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#F0E7D8"));
        p.drawRoundedRect(bar, 4, 4);
        const qreal segW = bar.width() * 0.34;
        const qreal t = (qSin(ms / 1000.0 * 2.6) + 1.0) / 2.0;
        const QRectF seg(bar.x() + (bar.width() - segW) * t, bar.y(), segW, bar.height());
        p.setBrush(QColor("#E8632A"));
        p.drawRoundedRect(seg, 4, 4);
    }

private:
    QTimer timer;
    QElapsedTimer elapsed;
};

// 预览占位层：绘制浅绿方格纸背景（与参考站点 .ac-grid 风格一致）
class FFPreviewPlaceholder : public QFrame
{
public:
    explicit FFPreviewPlaceholder(QWidget* parent = nullptr) : QFrame(parent) {}

protected:
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter painter(this);
        painter.fillRect(rect(), QColor("#EEF4E6"));
        painter.setPen(QPen(QColor("#D9E5CF"), 1));
        const int step = 22;
        for(int x = 0; x < width(); x += step){
            painter.drawLine(x, 0, x, height());
        }
        for(int y = 0; y < height(); y += step){
            painter.drawLine(0, y, width(), y);
        }
    }
};

}

FFCapWindow::FFCapWindow(QWidget *parent):
    QWidget(parent),
    ui(new Ui::FFCapWindow)
{
    evQueue = &FFEventQueue::getInstance();

    ui->setupUi(this);
    this->setWindowFlags(windowFlags() | Qt::FramelessWindowHint);
    setWindowTitle(QStringLiteral("录屏推流平台"));
    setMouseTracking(true);
    overlayNumbers.resize(3,-1);

    // ---------- 图标 ----------
    const QSize winBtnIconSize(16, 16);
    ui->minimizeBtn->setIcon(QIcon(QStringLiteral(":/image/minimize.svg")));
    ui->maximizeBtn->setIcon(QIcon(QStringLiteral(":/image/maximize_1.svg")));
    ui->closeBtn->setIcon(QIcon(QStringLiteral(":/image/close.svg")));
    ui->minimizeBtn->setIconSize(winBtnIconSize);
    ui->maximizeBtn->setIconSize(winBtnIconSize);
    ui->closeBtn->setIconSize(winBtnIconSize);
    ui->modeLogoLabel->setPixmap(QIcon(QStringLiteral(":/image/mode.svg")).pixmap(18, 18));
    ui->sourceLogoLabel->setPixmap(QIcon(QStringLiteral(":/image/inputSource.svg")).pixmap(18, 18));
    ui->captureConfigLogoLabel->setPixmap(QIcon(QStringLiteral(":/image/configuration.svg")).pixmap(18, 18));

    // 按钮/模式切换统一加上按压回弹 + 点击涟漪反馈
    FFClickFx::installFor(this);

    // ---------- 预览占位（方格纸 + 提示卡） ----------
    previewPlaceholder = new FFPreviewPlaceholder(ui->GLRenderWidget);
    previewPlaceholder->setObjectName(QStringLiteral("previewPlaceholder"));
    auto* placeholderLayout = new QVBoxLayout(previewPlaceholder);
    placeholderLayout->setContentsMargins(0, 0, 0, 0);
    placeholderLayout->setAlignment(Qt::AlignCenter);
    auto* hintCard = new QFrame(previewPlaceholder);
    hintCard->setObjectName(QStringLiteral("previewHintCard"));
    hintCard->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    auto* hintLayout = new QVBoxLayout(hintCard);
    hintLayout->setContentsMargins(26, 14, 26, 14);
    hintLayout->setSpacing(2);
    auto* hintTitle = new QLabel(QStringLiteral("选择右侧输入源开始预览"), hintCard);
    hintTitle->setObjectName(QStringLiteral("previewHintTitle"));
    hintTitle->setAlignment(Qt::AlignCenter);
    auto* hintSub = new QLabel(QStringLiteral("显示器 / 摄像头 / 视频文件"), hintCard);
    hintSub->setObjectName(QStringLiteral("previewHintSub"));
    hintSub->setAlignment(Qt::AlignCenter);
    hintLayout->addWidget(hintTitle);
    hintLayout->addWidget(hintSub);
    placeholderLayout->addWidget(hintCard);
    previewPlaceholder->setGeometry(ui->GLRenderWidget->rect());
    previewPlaceholder->lower();
    ui->GLRenderWidget->installEventFilter(this);

    // ---------- 录制前 3 秒倒计时悬浮窗（独立置顶，主窗口最小化后仍显示） ----------
    countdownOverlay = new FFCountdownOverlay();
    countdownTimer = new QTimer(this);
    countdownTimer->setTimerType(Qt::PreciseTimer);
    countdownTimer->setInterval(1000);
    connect(countdownTimer, &QTimer::timeout, this, &FFCapWindow::onCountdownTick);

    // ---------- 录制悬浮控制条（独立置顶，主窗口最小化后仍可暂停/停止/返回主界面） ----------
    recordBar = new FFRecordToolbar();
    connect(recordBar, &FFRecordToolbar::pauseClicked, this, [this](){
        togglePause();
    });
    connect(recordBar, &FFRecordToolbar::stopClicked, this, [this](){
        stopCapture();
    });
    connect(recordBar, &FFRecordToolbar::showMainClicked, this, [this](){
        showMainFromBar();
    });

    // 默认保存到系统视频目录下的绝对路径，避免相对路径受工作目录影响
    ui->captureLineEdit->setText(defaultCapturePath());
    ui->captureLineEdit->setCursorPosition(0);

    // 推流地址默认指向本机 MediaMTX（到 /live 为止）；自建服务器地址可通过环境变量 VIDEOCAPTURE_LIVE_URL 预设
    ui->liveLineEdit->setText(qEnvironmentVariable(
            "VIDEOCAPTURE_LIVE_URL", QStringLiteral("rtmp://127.0.0.1:1935/live")));
    ui->liveLineEdit->setCursorPosition(0);

    // 直播密钥提示标签：插入在推流地址行下方，直播/推流期间显示本次密钥与观看页
    liveKeyLabel = new QLabel(this);
    liveKeyLabel->setObjectName(QStringLiteral("liveKeyLabel"));
    liveKeyLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    liveKeyLabel->setWordWrap(true);
    liveKeyLabel->setStyleSheet(QStringLiteral(
            "QLabel#liveKeyLabel{color:#C8431A;font-size:10pt;font-weight:600;padding:1px 4px;}"));
    liveKeyLabel->hide();
    if(QBoxLayout* panelLayout = qobject_cast<QBoxLayout*>(ui->livePathLayout->parentWidget()->layout())){
        for(int i = 0; i < panelLayout->count(); ++i){
            QLayoutItem* item = panelLayout->itemAt(i);
            if(item && item->layout() == ui->livePathLayout){
                panelLayout->insertWidget(i + 1, liveKeyLabel);
                break;
            }
        }
    }

    // 检测当前 FFmpeg 构建的推流能力：RTMP/RTMPS -> FLV，SRT -> MPEGTS，RTSP 为封装器
    canLiveStream = (FFMuxer::protocolSupported("rtmp") && FFMuxer::outputFormatSupported("flv"))
            || (FFMuxer::protocolSupported("srt") && FFMuxer::outputFormatSupported("mpegts"))
            || FFMuxer::outputFormatSupported("rtsp");
    const QString liveTip = QStringLiteral(
                "推流地址填到 /live 为止，例如：\n"
                "rtmp://服务器IP:1935/live?user=publisher&pass=推流密码\n"
                "开始直播时会自动追加本次随机密钥（如 .../live/ABCDEFGHJKLM）\n"
                "支持 rtmp://、rtmps://、srt://、rtsp://；直播输出 1920×1080 · 30fps（约 1.8Mbps）\n"
                "观众打开观看页（默认 http://服务器IP:8886/）并输入密钥即可观看");
    ui->liveRadioButton->setToolTip(liveTip);
    ui->liveLabel->setToolTip(liveTip);
    ui->liveLineEdit->setToolTip(liveTip);
    const QString meetingTip = QStringLiteral(
                "远程会议：打开独立的会议模块\n"
                "在独立会议室窗口中选择共享屏幕/摄像头/麦克风/电脑声音，创建会议后生成密钥和加入链接\n"
                "对方用浏览器打开链接、填写名字和密钥即可加入，可看共享内容、听声音、开麦、开摄像头、发文字\n"
                "你可以在会议模块里看到成员列表、聊天消息和对方摄像头画面，并听到对方声音");
    ui->meetingRadioButton->setToolTip(meetingTip);
    if(!canLiveStream){
        ui->liveRadioButton->setEnabled(false);
        ui->meetingRadioButton->setEnabled(false);
    }

    // ---------- 设备列表与界面状态 ----------
    refreshDeviceList();
    updateSourceSummary();
    captureState = CaptureState::Idle;
    updateCaptureUI();

    // 窗口尺寸按屏幕可用区域自适应，避免在高 DPI 缩放的小屏幕上超出屏幕
    const int minW = 980;
    const int minH = 720;
    setMinimumSize(minW, minH);

    QScreen* screen = QGuiApplication::primaryScreen();
    if(screen){
        const QRect avail = screen->availableGeometry();
        const int margin = 40;
        int w = qMin(1240, avail.width() - margin);
        int h = qMin(880, avail.height() - margin);
        w = qMax(w, minW);
        h = qMax(h, minH);
        resize(w, h);
        move(avail.x() + qMax(0, (avail.width() - w) / 2),
             avail.y() + qMax(0, (avail.height() - h) / 2));
    }
    else{
        resize(1240, 860);
    }
}

FFCapWindow::~FFCapWindow()
{
    if(meetingModule){
        meetingModule->disconnect(this);
        meetingModule->hide();
        delete meetingModule;
        meetingModule = nullptr;
    }
    stopMeetingSession();
    if(countdownTimer){
        countdownTimer->stop();
    }
    if(countdownOverlay){
        countdownOverlay->hideOverlay();
        delete countdownOverlay;
        countdownOverlay = nullptr;
    }
    if(recordBar){
        recordBar->hideBar();
        delete recordBar;
        recordBar = nullptr;
    }
    {
        std::lock_guard<std::mutex> lock(previewFrameMutex);
        if(pendingScreenFrame){
            av_frame_free(&pendingScreenFrame);
        }
        if(pendingCameraFrame){
            av_frame_free(&pendingCameraFrame);
        }
        if(pendingVideoFrame){
            av_frame_free(&pendingVideoFrame);
        }
    }
    // 场景关闭时若后台设备扫描尚未结束，等待其退出，避免线程对象析构告警
    if(deviceThread && deviceThread->isRunning()){
        deviceThread->wait();
    }
    delete ui;
}

bool FFCapWindow::getMaxSizeFlag()
{
    return maxSizeFlag;
}

void FFCapWindow::setVFilter(FFVFilter *vFilter)
{
    this->vFilter = vFilter;
}

void FFCapWindow::setVRender(FFVRender *vRender_)
{
    vRender = vRender_;
}

void FFCapWindow::getOverlayPos(int *x, int *y, int *w, int *h, int type)
{
    switch (type) {
    case CAMERA:
        getCameraOverlayPos(x,y,w,h);
        break;
    case SCREEN:
        getScreenOverlayPos(x,y,w,h);
        break;
    case VIDEO:
        getVideoOverlayPos(x,y,w,h);
        break;
    default:
        break;
    }
}

void FFCapWindow::getCameraOverlayPos(int *x, int *y, int *w, int *h)
{
    std::lock_guard<std::mutex> lock(mutex);
    if(cameraWidget){
        cameraWidget->getOverlayPos(x,y,w,h);
    }
    else{
        *x = *y = *w = *h = 0;
    }
}

void FFCapWindow::getScreenOverlayPos(int *x, int *y, int *w, int *h)
{
    std::lock_guard<std::mutex> lock(mutex);
    if(screenWidget){
        screenWidget->getOverlayPos(x,y,w,h);
    }
    else{
        *x = *y = *w = *h = 0;
    }
}

void FFCapWindow::getVideoOverlayPos(int *x, int *y, int *w, int *h)
{
    std::lock_guard<std::mutex> lock(mutex);
    if(videoWidget){
        videoWidget->getOverlayPos(x,y,w,h);
    }
    else{
        *x = *y = *w = *h = 0;
    }
}

void FFCapWindow::changeUIState(QWidget *widget)
{
    widget->setEnabled(false);

    QTimer::singleShot(200,[widget](){
        widget->setEnabled(true);
    });
}

void FFCapWindow::repolish(QWidget* widget)
{
    if(!widget){
        return;
    }
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

void FFCapWindow::refreshDeviceList()
{
    if(deviceScanning){
        return;
    }
    deviceScanning = true;

    // 记录当前选择，扫描完成后尽量恢复
    pendingCameraUrl = hasCameraDevices ? ui->cameraComboBox->currentData().toString() : QString();
    pendingMicrophoneUrl = hasMicrophoneDevices ? ui->microphoneComboBox->currentData().toString() : QString();

    {
        const QSignalBlocker blocker(ui->cameraComboBox);
        ui->cameraComboBox->clear();
        ui->cameraComboBox->addItem(QStringLiteral("正在扫描摄像头…"), QString());
    }
    {
        const QSignalBlocker blocker(ui->microphoneComboBox);
        ui->microphoneComboBox->clear();
        ui->microphoneComboBox->addItem(QStringLiteral("正在扫描麦克风…"), QString());
    }
    hasCameraDevices = false;
    hasMicrophoneDevices = false;
    updateInteractiveState();

    // dshow 设备枚举约需 1 秒，放到后台线程执行，避免阻塞界面线程造成卡顿
    QThread* thread = QThread::create([this](){
        const QList<FFDShowDevice> cameras = FFCaptureUtil::listDShowDevices(true);
        const QList<FFDShowDevice> microphones = FFCaptureUtil::listDShowDevices(false);
        QMetaObject::invokeMethod(this, [this, cameras, microphones](){
            applyDeviceList(cameras, microphones);
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    deviceThread = thread;
    thread->start();
}

void FFCapWindow::applyDeviceList(const QList<FFDShowDevice>& cameras, const QList<FFDShowDevice>& microphones)
{
    deviceScanning = false;

    const bool cameraWasChecked = ui->cameraCheckBox->isChecked();
    const bool microphoneWasChecked = ui->microphoneCheckBox->isChecked();

    // 摄像头（DirectShow 视频设备）
    hasCameraDevices = !cameras.isEmpty();
    {
        const QSignalBlocker blocker(ui->cameraComboBox);
        ui->cameraComboBox->clear();
        for(const FFDShowDevice& dev : cameras){
            ui->cameraComboBox->addItem(dev.name, QStringLiteral("video=") + dev.name);
        }
        if(cameras.isEmpty()){
            ui->cameraComboBox->addItem(QStringLiteral("未检测到摄像头设备"), QString());
        }
        else{
            const int index = ui->cameraComboBox->findData(pendingCameraUrl);
            if(index >= 0){
                ui->cameraComboBox->setCurrentIndex(index);
            }
        }
    }

    // 麦克风（DirectShow 音频设备）
    hasMicrophoneDevices = !microphones.isEmpty();
    {
        const QSignalBlocker blocker(ui->microphoneComboBox);
        ui->microphoneComboBox->clear();
        for(const FFDShowDevice& dev : microphones){
            ui->microphoneComboBox->addItem(dev.name, QStringLiteral("audio=") + dev.name);
        }
        if(microphones.isEmpty()){
            ui->microphoneComboBox->addItem(QStringLiteral("未检测到麦克风设备"), QString());
        }
        else{
            const int index = ui->microphoneComboBox->findData(pendingMicrophoneUrl);
            if(index >= 0){
                ui->microphoneComboBox->setCurrentIndex(index);
            }
        }
    }

    // 设备刷新后若当前勾选的设备已不可用，则自动取消勾选；若选择发生了变化则重新打开
    if(cameraWasChecked){
        if(!hasCameraDevices || currentCameraUrl().isEmpty()){
            const QSignalBlocker blocker(ui->cameraCheckBox);
            ui->cameraCheckBox->setChecked(false);
            closeCameraSource();
        }
        else if(currentCameraUrl() != pendingCameraUrl){
            closeCameraSource();
            openCameraSource();
        }
    }
    if(microphoneWasChecked){
        if(!hasMicrophoneDevices || currentMicrophoneUrl().isEmpty()){
            const QSignalBlocker blocker(ui->microphoneCheckBox);
            ui->microphoneCheckBox->setChecked(false);
            if(captureCtx){
                evQueue->enqueue(new FFCloseSourceEvent(captureCtx, MICROPHONE));
            }
        }
        else if(currentMicrophoneUrl() != pendingMicrophoneUrl && captureCtx){
            evQueue->enqueue(new FFCloseSourceEvent(captureCtx, MICROPHONE));
            evQueue->enqueue(new FFOpenSourceEvent(captureCtx, MICROPHONE, currentMicrophoneUrl().toStdString(), "dshow"));
        }
    }

    updateSourceSummary();
    updateInteractiveState();
    emit devicesUpdated();
}

QString FFCapWindow::currentCameraUrl() const
{
    if(!hasCameraDevices){
        return QString();
    }
    return ui->cameraComboBox->currentData().toString();
}

QString FFCapWindow::currentMicrophoneUrl() const
{
    if(!hasMicrophoneDevices){
        return QString();
    }
    return ui->microphoneComboBox->currentData().toString();
}

void FFCapWindow::openCameraSource()
{
    if(cameraWidget || !captureCtx){
        return;
    }
    const QString url = currentCameraUrl();
    if(url.isEmpty()){
        return;
    }
    cameraWidget = new FFRenderWidget(vFilter, CAMERA, ui->GLRenderWidget);
    cameraWidget->setVisible(true);
    const bool primary = renderWidgetSet.isEmpty();
    renderWidgetSet.insert(cameraWidget);
    placeNewPreview(cameraWidget, primary);
    adjustStatckNumber(CAMERA);
    updatePreviewInteractivity();

    evQueue->enqueue(new FFOpenSourceEvent(captureCtx, CAMERA, url.toStdString(), "dshow"));
}

void FFCapWindow::closeCameraSource()
{
    if(!cameraWidget){
        return;
    }
    auto iter = renderWidgetSet.find(cameraWidget);
    if(iter != renderWidgetSet.end()){
        renderWidgetSet.erase(iter);
    }
    cameraWidget->setFilterPos(0,0,0,0);
    delete cameraWidget;
    cameraWidget = nullptr;
    updatePreviewInteractivity();

    if(captureCtx){
        evQueue->enqueue(new FFCloseSourceEvent(captureCtx, CAMERA));
    }
}

void FFCapWindow::placeNewPreview(FFRenderWidget *widget, bool primary)
{
    if(!widget || !ui->GLRenderWidget){
        return;
    }
    const QRect area = ui->GLRenderWidget->rect().adjusted(16, 16, -16, -16);
    if(area.width() < 80 || area.height() < 60){
        return;
    }

    int w = 0;
    int h = 0;
    int x = 0;
    int y = 0;
    if(primary){
        // 首个视频源：按 16:9 适配预览区域并居中显示
        w = area.width();
        h = w * 9 / 16;
        if(h > area.height()){
            h = area.height();
            w = h * 16 / 9;
        }
        x = area.x() + (area.width() - w) / 2;
        y = area.y() + (area.height() - h) / 2;
    }
    else{
        // 画中画：放在预览区域右下角
        w = qBound(200, area.width() * 34 / 100, 420);
        h = w * 9 / 16;
        x = area.right() - w + 1;
        y = area.bottom() - h + 1;
    }

    widget->setGeometry(x, y, w, h);
    widget->calcPos();
    int ox = 0;
    int oy = 0;
    int ow = 0;
    int oh = 0;
    widget->getOverlayPos(&ox, &oy, &ow, &oh);
    widget->setFilterPos(ox, oy, ow, oh);
}

void FFCapWindow::updateSourceSummary()
{
    QStringList active;
    if(ui->screenCheckBox->isChecked()){
        active << QStringLiteral("显示器采集");
    }
    if(ui->cameraCheckBox->isChecked()){
        active << QStringLiteral("摄像头 · %1").arg(ui->cameraComboBox->currentText());
    }
    if(ui->videoCheckBox->isChecked()){
        active << (videoFileName.isEmpty()
                   ? QStringLiteral("视频文件")
                   : QStringLiteral("视频文件 · %1").arg(videoFileName));
    }
    if(ui->microphoneCheckBox->isChecked()){
        active << QStringLiteral("麦克风 · %1").arg(ui->microphoneComboBox->currentText());
    }
    if(ui->audioCheckBox->isChecked()){
        active << QStringLiteral("桌面音频");
    }

    ui->previewInfoLabel->setText(active.isEmpty()
                                  ? QStringLiteral("未选择输入源")
                                  : active.join(QStringLiteral("  ·  ")));
    updateResolutionLabel();
}

void FFCapWindow::updateInteractiveState()
{
    const bool idle = (captureState == CaptureState::Idle);
    const bool captureMode = ui->captureRadioButton->isChecked();

    ui->screenCheckBox->setEnabled(idle);
    ui->videoCheckBox->setEnabled(idle);
    ui->cameraCheckBox->setEnabled(idle && !deviceScanning && hasCameraDevices);
    ui->cameraComboBox->setEnabled(idle && !deviceScanning && hasCameraDevices);
    ui->microphoneCheckBox->setEnabled(idle && !deviceScanning && hasMicrophoneDevices);
    ui->microphoneComboBox->setEnabled(idle && !deviceScanning && hasMicrophoneDevices);
    ui->audioCheckBox->setEnabled(idle);
    ui->refreshDevicesBtn->setEnabled(idle && !deviceScanning);

    ui->captureRadioButton->setEnabled(idle);
    ui->liveRadioButton->setEnabled(idle);
    ui->meetingRadioButton->setEnabled(idle && canLiveStream);
    ui->captureLineEdit->setEnabled(idle && captureMode);
    ui->browseBtn->setEnabled(idle && captureMode);
    ui->liveLineEdit->setEnabled(idle && !captureMode);
    // 倒计时期间禁用开始键，避免重复触发；停止键保留用于取消
    ui->startBtn->setEnabled(captureState != CaptureState::Countdown);
}

void FFCapWindow::updateCaptureUI()
{
    const bool idle = (captureState == CaptureState::Idle);
    const bool recording = (captureState == CaptureState::Recording);
    const bool countdown = (captureState == CaptureState::Countdown);

    // 录制中显示暂停图标(start.svg)，空闲/暂停/倒计时显示播放图标(pause.svg)
    ui->startBtn->setIcon(QIcon(recording ? QStringLiteral(":/image/start.svg")
                                          : QStringLiteral(":/image/pause.svg")));
    ui->startBtn->setIconSize(QSize(30, 30));
    if(countdown){
        ui->startBtn->setToolTip(ui->meetingRadioButton->isChecked() ? QStringLiteral("倒计时结束后自动开始会议")
                                  : (ui->liveRadioButton->isChecked() ? QStringLiteral("倒计时结束后自动开始直播")
                                                                     : QStringLiteral("倒计时结束后自动开始录制")));
    }
    else if(recording){
        ui->startBtn->setToolTip(QStringLiteral("暂停"));
    }
    else if(captureState == CaptureState::Paused){
        ui->startBtn->setToolTip(QStringLiteral("继续"));
    }
    else{
        ui->startBtn->setToolTip(ui->meetingRadioButton->isChecked() ? QStringLiteral("开始会议（3 秒倒计时）")
                                  : (ui->liveRadioButton->isChecked() ? QStringLiteral("开始直播（3 秒倒计时）")
                                                                     : QStringLiteral("开始录制（3 秒倒计时）")));
    }

    ui->stopBtn->setIcon(QIcon(QStringLiteral(":/image/stop.svg")));
    ui->stopBtn->setIconSize(QSize(24, 24));
    ui->stopBtn->setEnabled(!idle);
    ui->stopBtn->setToolTip(countdown ? QStringLiteral("取消倒计时") : QStringLiteral("停止"));

    updateInteractiveState();
    updatePreviewActivity();
    updateRecordBar();
    updateLiveKeyLabel();
}

void FFCapWindow::init(FFCaptureContext *captureCtx_)
{
    captureCtx = captureCtx_;
}

bool FFCapWindow::peekVideoReady()
{
    return vRender->peekReadyFlag();
}

AVFrame *FFCapWindow::takePendingFrame(AVFrame *&slot)
{
    AVFrame* frame = slot;
    slot = nullptr;
    return frame;
}

void FFCapWindow::postScreenFrame(AVFrame *frame)
{
    if(frame == nullptr){
        return;
    }
    {
        std::lock_guard<std::mutex> lock(previewFrameMutex);
        if(pendingScreenFrame){
            av_frame_free(&pendingScreenFrame);
        }
        pendingScreenFrame = frame;
    }
    if(!previewFramePosted.exchange(true)){
        QMetaObject::invokeMethod(this, "applyPendingPreviewFrames", Qt::QueuedConnection);
    }
}

void FFCapWindow::postCameraFrame(AVFrame *frame)
{
    if(frame == nullptr){
        return;
    }
    {
        std::lock_guard<std::mutex> lock(previewFrameMutex);
        if(pendingCameraFrame){
            av_frame_free(&pendingCameraFrame);
        }
        pendingCameraFrame = frame;
    }
    if(!previewFramePosted.exchange(true)){
        QMetaObject::invokeMethod(this, "applyPendingPreviewFrames", Qt::QueuedConnection);
    }
}

void FFCapWindow::postVideoFrame(AVFrame *frame)
{
    if(frame == nullptr){
        return;
    }
    {
        std::lock_guard<std::mutex> lock(previewFrameMutex);
        if(pendingVideoFrame){
            av_frame_free(&pendingVideoFrame);
        }
        pendingVideoFrame = frame;
    }
    if(!previewFramePosted.exchange(true)){
        QMetaObject::invokeMethod(this, "applyPendingPreviewFrames", Qt::QueuedConnection);
    }
}

void FFCapWindow::applyPendingPreviewFrames()
{
    AVFrame* screen = nullptr;
    AVFrame* camera = nullptr;
    AVFrame* video = nullptr;
    {
        std::lock_guard<std::mutex> lock(previewFrameMutex);
        screen = takePendingFrame(pendingScreenFrame);
        camera = takePendingFrame(pendingCameraFrame);
        video = takePendingFrame(pendingVideoFrame);
        previewFramePosted.store(false);
    }
    if(previewUploadPaused){
        // 窗口在后台/最小化：不刷新预览画面（录制链路不受影响）
        if(screen){
            av_frame_free(&screen);
        }
        if(camera){
            av_frame_free(&camera);
        }
        if(video){
            av_frame_free(&video);
        }
        return;
    }
    if(screen){
        sendScreenFrame(screen);
    }
    if(camera){
        sendCameraFrame(camera);
    }
    if(video){
        sendVideoFrame(video);
    }
}

void FFCapWindow::sendCameraFrame(AVFrame *frame)
{
    if(cameraWidget){
        cameraWidget->setYUVData(frame);
    }
    else{
        av_frame_unref(frame);
        av_frame_free(&frame);
    }
}

void FFCapWindow::sendVideoFrame(AVFrame *frame)
{
    if(videoWidget){
        videoWidget->setYUVData(frame);
    }
    else{
        av_frame_unref(frame);
        av_frame_free(&frame);
    }
}

void FFCapWindow::sendScreenFrame(AVFrame *frame)
{
    if(screenWidget){
        screenWidget->setYUVData(frame);
    }
    else{
        av_frame_unref(frame);
        av_frame_free(&frame);
    }
}

void FFCapWindow::rebuildPaperCache()
{
    // 生成 18×18 逻辑像素的点阵纸纹瓦片，绘制时平铺即可；
    // 窗口缩放时无需重绘整张点阵底图，拖动/缩放窗口不再卡顿
    const qreal dpr = devicePixelRatioF();
    const int tileLogical = 18;
    const int tilePhysical = qMax(1, qRound(tileLogical * dpr));

    paperCache = QPixmap(tilePhysical, tilePhysical);
    paperCache.fill(QColor("#F8F5EE"));
    paperCache.setDevicePixelRatio(dpr);

    QPainter painter(&paperCache);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(43, 33, 24, 18));
    painter.drawEllipse(QPointF(tileLogical / 2.0, tileLogical / 2.0), 1.0, 1.0);
}

void FFCapWindow::paintEvent(QPaintEvent *event)
{
    QWidget::paintEvent(event);

    const qreal dpr = devicePixelRatioF();
    if(paperCache.isNull() || !qFuzzyCompare(paperCache.devicePixelRatio(), dpr)){
        rebuildPaperCache();
    }

    QPainter painter(this);
    painter.fillRect(rect(), QColor("#F8F5EE"));
    if(!paperCache.isNull()){
        painter.drawTiledPixmap(rect(), paperCache);
    }

    // 卡片的硬投影
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setBrush(QColor(43, 33, 24, 46));
    const QList<QWidget*> cards = {
        static_cast<QWidget*>(ui->previewCard),
        static_cast<QWidget*>(ui->modeCard),
        static_cast<QWidget*>(ui->sourceCard),
        static_cast<QWidget*>(ui->settingsCard)
    };
    for(QWidget* card : cards){
        if(card){
            // card->geometry() 是相对各自父容器的坐标；右侧卡片在 sidePanel 里，
            // 必须映射到窗口坐标，否则硬投影会画到错误位置，卡片右/下边缘也就看不到投影。
            const QPoint topLeft = card->mapTo(this, QPoint(0, 0));
            painter.drawRoundedRect(QRect(topLeft, card->size()).translated(4, 4), 14, 14);
        }
    }

    // 整体墨色描边
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor("#2B2118"), 2));
    painter.drawRect(rect().adjusted(1, 1, -1, -1));
}

void FFCapWindow::mousePressEvent(QMouseEvent *event)
{
    systemOperating = false;
    // 最大化状态下禁止拖拽/缩放：对最大化窗口调用 setGeometry 会导致窗口抖动、闪屏甚至异常还原
    if(isMaximized() || maxSizeFlag){
        resizeDir = NODIR;
        QWidget::mousePressEvent(event);
        return;
    }
    if (event->button() == Qt::LeftButton) {
        dragPos = event->globalPos() - frameGeometry().topLeft(); // 记录鼠标按下时相对窗口左上角的偏移
        initialGeometry = this->geometry(); // 记录窗口初始几何信息
        resizeDir = getResizeDirction(event->pos());

        // 边缘/角落缩放优先交给系统处理（更跟手，命中区域为 BORDER_WIDTH 宽的边缘带）
        if (resizeDir != NODIR && !maxSizeFlag && windowHandle()) {
            Qt::Edges edges;
            switch (resizeDir) {
            case TOP: edges = Qt::TopEdge; break;
            case BOTTOM: edges = Qt::BottomEdge; break;
            case LEFT: edges = Qt::LeftEdge; break;
            case RIGHT: edges = Qt::RightEdge; break;
            case BOTTOM_LEFT: edges = Qt::BottomEdge | Qt::LeftEdge; break;
            case BOTTOM_RIGHT: edges = Qt::BottomEdge | Qt::RightEdge; break;
            case TOP_LEFT: edges = Qt::TopEdge | Qt::LeftEdge; break;
            case TOP_RIGHT: edges = Qt::TopEdge | Qt::RightEdge; break;
            default: break;
            }
            if (edges && windowHandle()->startSystemResize(edges)) {
                systemOperating = true;
                resizeDir = NODIR;
                event->accept();
                return;
            }
        }
        // 非边缘区域按住窗口：使用系统原生移动（窗口移动由系统合成，避免逐帧 move() 卡顿）
        if (resizeDir == NODIR && !maxSizeFlag && windowHandle() && windowHandle()->startSystemMove()) {
            systemOperating = true;
            event->accept();
            return;
        }
        event->accept();
    }
}

void FFCapWindow::mouseMoveEvent(QMouseEvent *event)
{
    if (systemOperating) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    if(isMaximized() || maxSizeFlag){
        setCursor(Qt::ArrowCursor);
        QWidget::mouseMoveEvent(event);
        return;
    }

    // 需要过滤掉QComboBox，否则会瞬移
    QWidget *clickedWidget = childAt(event->pos());
    if (clickedWidget && clickedWidget->isWidgetType() && qobject_cast<QComboBox*>(clickedWidget)) {
        return; // 点击在 QComboBox 上，不执行窗口操作
    }

    if (event->buttons() & Qt::LeftButton && resizeDir != NODIR) {
        QPoint delta = event->globalPos() - (dragPos + initialGeometry.topLeft());
        // 计算鼠标相对于窗口初始位置的偏移
        QRect newGeometry = initialGeometry;
        switch (resizeDir) {
        case TOP:
            newGeometry.setTop(newGeometry.top() + delta.y());
            break;
        case BOTTOM:
            newGeometry.setBottom(newGeometry.bottom() + delta.y());
            break;
        case LEFT:
            newGeometry.setLeft(newGeometry.left() + delta.x());
            break;
        case RIGHT:
            newGeometry.setRight(newGeometry.right() + delta.x());
            break;
        case BOTTOM_LEFT:
            newGeometry.setLeft(newGeometry.left() + delta.x());
            newGeometry.setBottom(newGeometry.bottom() + delta.y());
            break;
        case BOTTOM_RIGHT:
            newGeometry.setRight(newGeometry.right() + delta.x());
            newGeometry.setBottom(newGeometry.bottom() + delta.y());
            break;
        default:
            break;
        }

        bool canResize = true;
        if ((resizeDir == TOP || resizeDir == BOTTOM) && newGeometry.height() < this->minimumHeight()) {
            newGeometry.setTop(initialGeometry.top() + initialGeometry.height() - this->minimumHeight());
            canResize = false;
        }
        else if ((resizeDir == LEFT || resizeDir == RIGHT) && newGeometry.width() < this->minimumWidth()) {
            if (resizeDir == LEFT) {
                newGeometry.setLeft(initialGeometry.right() - this->minimumWidth());
            }
            else {
                newGeometry.setRight(initialGeometry.left() + this->minimumWidth());
            }
            canResize = false;
        }
        // 添加左下角缩放最小尺寸判断
        else if (resizeDir == BOTTOM_LEFT) {
            if (newGeometry.width() < this->minimumWidth()) {
                newGeometry.setLeft(initialGeometry.right() - this->minimumWidth());
                canResize = false;
            }
            if (newGeometry.height() < this->minimumHeight()) {
                newGeometry.setBottom(initialGeometry.top() + this->minimumHeight());
                canResize = false;
            }
        }
        // 添加右下角缩放最小尺寸判断
        else if (resizeDir == BOTTOM_RIGHT) {
            if (newGeometry.width() < this->minimumWidth()) {
                newGeometry.setRight(initialGeometry.left() + this->minimumWidth());
                canResize = false;
            }
            if (newGeometry.height() < this->minimumHeight()) {
                newGeometry.setBottom(initialGeometry.top() + this->minimumHeight());
                canResize = false;
            }
        }

        if (canResize) {
            this->setGeometry(newGeometry);
        }
    }
    else {
        ResizeDir dir = getResizeDirction(event->pos());
        switch (dir) {
        case TOP:
        case BOTTOM:
            setCursor(Qt::SizeVerCursor);
            break;
        case LEFT:
        case RIGHT:
            setCursor(Qt::SizeHorCursor);
            break;
        case BOTTOM_LEFT:
            setCursor(Qt::SizeBDiagCursor);
            break;
        case BOTTOM_RIGHT:
            setCursor(Qt::SizeFDiagCursor);
            break;
        default:
            setCursor(Qt::ArrowCursor);
            break;
        }
        QWidget::mouseMoveEvent(event);
    }
}

void FFCapWindow::mouseReleaseEvent(QMouseEvent *event)
{

    if (event->button() == Qt::LeftButton) {
        systemOperating = false;
        resizeDir = NODIR;
        setCursor(Qt::ArrowCursor);
    }
}

void FFCapWindow::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange) {
        // 跟踪实际的窗口状态（包括通过系统快捷键/双击标题栏触发的最大化）
        const bool maximized = isMaximized();
        if (maximized != maxSizeFlag) {
            maxSizeFlag = maximized;
            if(maximized){
                // 进入最大化时终止任何尚未结束的拖拽/缩放操作
                systemOperating = false;
                resizeDir = NODIR;
            }
            ui->maximizeBtn->setIcon(QIcon(maximized ? QStringLiteral(":/image/maximize_0.svg")
                                                     : QStringLiteral(":/image/maximize_1.svg")));
            ui->maximizeBtn->setToolTip(maximized ? QStringLiteral("还原") : QStringLiteral("最大化"));
        }
        updatePreviewActivity();
    }
    else if(event->type() == QEvent::ActivationChange){
        updatePreviewActivity();
    }
}

void FFCapWindow::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    updatePreviewActivity();
}

void FFCapWindow::updatePreviewActivity()
{
    if(!captureCtx || !isVisible() || evQueue == nullptr){
        return;
    }
    // 仅当本程序处于前台且未最小化时才认为预览可见；
    // 打开下拉框/弹窗时仍视为前台，避免误暂停
    const bool meetingUIOpen = (meetingModule && meetingModule->isVisible());
    const bool appActive = (isActiveWindow() || QApplication::activePopupWidget() != nullptr
                            || QApplication::activeModalWidget() != nullptr)
            && !isMinimized();
    previewUploadPaused = !appActive;

    const bool recordingLike = (captureState == CaptureState::Recording
                                || captureState == CaptureState::Paused
                                || captureState == CaptureState::Countdown);

    if(!appActive && !recordingLike && !meetingUIOpen){
        // 窗口不在前台且未录制/会议：关闭屏幕采集源，彻底停止 gdigrab 抓屏，避免拖慢其他程序
        if(ui->screenCheckBox->isChecked() && screenWidget && !screenSourceSuspended){
            screenSourceSuspended = true;
            screenWidget->setFilterPos(0, 0, 0, 0);
            evQueue->enqueue(new FFCloseSourceEvent(captureCtx, SCREEN));
        }
    }
    else if((appActive || meetingUIOpen) && screenSourceSuspended){
        // 回到前台或独立会议模块仍打开：恢复屏幕采集
        screenSourceSuspended = false;
        if(ui->screenCheckBox->isChecked() && screenWidget){
            screenWidget->calcPos();
            int ox = 0, oy = 0, ow = 0, oh = 0;
            screenWidget->getOverlayPos(&ox, &oy, &ow, &oh);
            screenWidget->setFilterPos(ox, oy, ow, oh);
            evQueue->enqueue(new FFOpenSourceEvent(captureCtx, SCREEN, FFCaptureURLS::SCREEN_URL, "gdigrab"));
        }
    }
}

void FFCapWindow::updatePreviewInteractivity()
{
    // 单路预览铺满预览区、不可拖动缩放；存在画中画（多路源）时才允许拖动调整
    const bool interactive = (renderWidgetSet.size() > 1);
    for(FFRenderWidget* widget : renderWidgetSet){
        if(widget){
            widget->setInteractive(interactive);
        }
    }
}
void FFCapWindow::resizeEvent(QResizeEvent *event)
{
    // 单路预览始终按预览区等比适配并居中，避免最大化/缩放后画面变形或越界
    const bool singlePreview = (renderWidgetSet.size() == 1);
    for(auto pChildWidget : renderWidgetSet){
        if(pChildWidget == nullptr){
            continue;
        }
        if(singlePreview){
            placeNewPreview(pChildWidget, true);
            pChildWidget->setMoveFlag(false);
            continue;
        }
        if(pChildWidget->getMoveFlag()){
            calcChildWidget(pChildWidget);
            pChildWidget->setMoveFlag(false);
        }

        resizeChildWidget(pChildWidget);
    }
    if(meetingLaunchOverlay && meetingLaunchOverlay->isVisible()){
        meetingLaunchOverlay->setGeometry(rect());
        meetingLaunchOverlay->raise();
    }
    QWidget::resizeEvent(event);
}

bool FFCapWindow::eventFilter(QObject *watched, QEvent *event)
{
    if(watched == ui->GLRenderWidget && event->type() == QEvent::Resize){
        if(previewPlaceholder){
            previewPlaceholder->setGeometry(ui->GLRenderWidget->rect());
            previewPlaceholder->lower();
        }
    }
    return QWidget::eventFilter(watched, event);
}

void FFCapWindow::on_closeBtn_clicked()
{
    this->close();
}

void FFCapWindow::toggleMaximize()
{
    for(auto pChildWidget : renderWidgetSet){
        if(pChildWidget == nullptr || !pChildWidget->getMoveFlag()){
            continue;
        }
        calcChildWidget(pChildWidget);
        resizeChildWidget(pChildWidget);

        pChildWidget->setMoveFlag(false);
    }

    if (isMaximized()) {
        showNormal();
    }
    else {
        showMaximized();
    }
}

void FFCapWindow::on_maximizeBtn_clicked()
{
    toggleMaximize();
}
void FFCapWindow::on_minimizeBtn_clicked()
{
    showMinimized();
}

enum ResizeDir FFCapWindow::getResizeDirction(const QPoint &pos)
{
    enum ResizeDir ret = NODIR;
    if (pos.x() < BORDER_WIDTH) {
        ret = LEFT;
    }
    else if (pos.x() > width() - BORDER_WIDTH) {
        ret = RIGHT;
    }
    else if (pos.y() < BORDER_WIDTH) {
        ret = TOP;
    }
    else if (pos.y() > height() - BORDER_WIDTH) {
        ret = BOTTOM;
    }

    if(pos.x() < BORDER_WIDTH && pos.y() > height() - BORDER_WIDTH){
        ret = BOTTOM_LEFT;
    }

    else if(pos.x() > width() - BORDER_WIDTH && pos.y() > height() - BORDER_WIDTH){
        ret = BOTTOM_RIGHT;
    }
    return ret;
}

void FFCapWindow::resizeChildWidget(FFRenderWidget *pChildWidget)
{
    QRect glRect = ui->GLRenderWidget->geometry();

    int newX = glRect.x() + glRect.width() * pChildWidget->xRatio;
    int newY = glRect.y() + glRect.height() * pChildWidget->yRatio;
    int newWidth = glRect.width() * pChildWidget->widthRatio;
    int newHeight = glRect.height() * pChildWidget->heightRatio;
    pChildWidget->setGeometry(newX, newY, newWidth, newHeight);
}

void FFCapWindow::calcChildWidget(FFRenderWidget *pChildWidget)
{
    QRect glRect = ui->GLRenderWidget->geometry();

    pChildWidget->xRatio = (pChildWidget->x() - glRect.x()) / (qreal)glRect.width();
    pChildWidget->yRatio = (pChildWidget->y() - glRect.y()) / (qreal)glRect.height();
    pChildWidget->widthRatio = pChildWidget->width() / (qreal)glRect.width();
    pChildWidget->heightRatio = pChildWidget->height() / (qreal)glRect.height();
}


void FFCapWindow::adjustStatckNumber(int type)
{
    overlayNumbers[0] = type;

    switch (type) {
    case VIDEO:
        if (cameraWidget && screenWidget) {
            if (cameraWidget->getStackNumber() > screenWidget->getStackNumber()) {
                setStackOrder(cameraWidget, screenWidget);  //2,3
            }
            else {
                setStackOrder(screenWidget, cameraWidget);
            }
        }
        else {
            setStackOrder(cameraWidget, screenWidget);
        }
        break;

    case CAMERA:
        if(videoWidget && screenWidget){
            if(videoWidget->getStackNumber() > screenWidget->getStackNumber()){
                setStackOrder(videoWidget, screenWidget);
            }
            else{
                setStackOrder(screenWidget, videoWidget);
            }

        }
        else{
            setStackOrder(videoWidget, screenWidget);
        }
        break;

    case SCREEN:
        if(videoWidget && cameraWidget){
            if(videoWidget->getStackNumber() > cameraWidget->getStackNumber()){
                setStackOrder(videoWidget, cameraWidget);
            }
            else{
                setStackOrder(cameraWidget, videoWidget);
            }
        }
        else{
            setStackOrder(videoWidget, cameraWidget);
        }
        break;
    }
}

const std::vector<int>& FFCapWindow::getOverlayNumbers()
{
    return overlayNumbers;
}

void FFCapWindow::onSourceOpenFailed(int type)
{
    // 输入源打开失败时把对应复选框恢复为未选中状态，并清理已创建的预览控件
    QString name;
    switch (type) {
    case CAMERA:
        name = QStringLiteral("摄像头");
        ui->cameraCheckBox->setChecked(false);
        break;
    case SCREEN:
        name = QStringLiteral("显示器采集");
        ui->screenCheckBox->setChecked(false);
        break;
    case VIDEO:
        name = QStringLiteral("视频文件");
        ui->videoCheckBox->setChecked(false);
        break;
    case MICROPHONE:
        name = QStringLiteral("麦克风");
        ui->microphoneCheckBox->setChecked(false);
        break;
    case AUDIO:
        name = QStringLiteral("桌面音频");
        ui->audioCheckBox->setChecked(false);
        break;
    default:
        break;
    }
    updateSourceSummary();
    if(!name.isEmpty()){
        ui->previewInfoLabel->setText(QStringLiteral("%1打开失败，已自动取消该输入源").arg(name));
    }
    if(meetingFromModule && type == CAMERA){
        meetingShareCameraActive = false;
        refreshMeetingShareSummary();
        emit meetingMediaStateChanged(meetingShareMicActive, meetingShareCameraActive);
    }
    else if(meetingFromModule && type == MICROPHONE){
        meetingShareMicActive = false;
        refreshMeetingShareSummary();
        emit meetingMediaStateChanged(meetingShareMicActive, meetingShareCameraActive);
    }
}

void FFCapWindow::onStartFailed(const QString &reason)
{
    // 录制/推流启动失败时恢复界面状态，并明确告知失败原因
    if(countdownTimer){
        countdownTimer->stop();
    }
    if(countdownOverlay){
        countdownOverlay->hideOverlay();
    }
    currentLiveKey.clear();
    currentLiveViewerUrl.clear();
    currentLiveDirectUrl.clear();
    stopMeetingSession();
    meetingFromModule = false;
    captureState = CaptureState::Idle;
    ui->captureProcessTimeLabel->setText("00:00:00");
    updateCaptureUI();
    const QString detail = reason.trimmed().isEmpty()
            ? QStringLiteral("初始化录制/推流失败，请检查输出路径或推流地址")
            : reason.trimmed();
    if(meetingModule && meetingModule->isInMeeting()){
        meetingModule->handleMeetingStartFailed(detail);
        return;
    }
    ui->previewInfoLabel->setText(QStringLiteral("启动失败"));
    FFThemeDialog::showWarning(this, QStringLiteral("无法开始"), detail);
}

QString FFCapWindow::generateLiveKey() const
{
    // 32 进制无歧义字符（去掉 0/O/1/I），12 位约 60 bit 随机熵，无法被猜到
    static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    QString raw;
    raw.reserve(12);
    for(int i = 0; i < 12; ++i){
        raw.append(QLatin1Char(alphabet[QRandomGenerator::system()->bounded(32)]));
    }
    return raw;
}

QString FFCapWindow::formatLiveKey(const QString& rawKey)
{
    if(rawKey.size() != 12){
        return rawKey;
    }
    return rawKey.left(4) + QStringLiteral("-") + rawKey.mid(4, 4) + QStringLiteral("-") + rawKey.right(4);
}

void FFCapWindow::updateLiveKeyLabel()
{
    if(liveKeyLabel == nullptr){
        return;
    }
    const bool isMeeting = ui->meetingRadioButton->isChecked();
    const bool liveActive = (captureState != CaptureState::Idle)
            && (ui->liveRadioButton->isChecked() || isMeeting) && !currentLiveKey.isEmpty();
    if(!liveActive){
        liveKeyLabel->hide();
        return;
    }
    if(isMeeting){
        liveKeyLabel->setText(QStringLiteral("会议密钥：%1　｜　加入链接：%2（对方输入密钥加入）")
                              .arg(formatLiveKey(currentLiveKey), currentLiveViewerUrl));
    }
    else{
        liveKeyLabel->setText(QStringLiteral("直播密钥：%1　｜　观看页：%2（观众输入密钥观看）")
                              .arg(formatLiveKey(currentLiveKey), currentLiveViewerUrl));
    }
    liveKeyLabel->show();
}

void FFCapWindow::startMeetingSession()
{
    if(meetingActive || currentLiveKey.isEmpty()){
        return;
    }
    stopMeetingSession();

    meetingPanel = new FFMeetingPanel(nullptr);
    meetingPanel->setRoomInfo(formatLiveKey(currentLiveKey), currentLiveViewerUrl);
    meetingPanel->setConnectionState(false, QStringLiteral("正在连接会议服务器…"));
    connect(meetingPanel, &FFMeetingPanel::endMeetingRequested, this, [this](){
        stopCapture();
    });
    connect(meetingPanel, &FFMeetingPanel::chatSendRequested, this, [this](const QString& text){
        if(meetingClient){
            meetingClient->sendChat(text);
        }
    });

    meetingClient = new FFMeetingClient(this);
    connect(meetingClient, &FFMeetingClient::connected, this, [this](){
        if(meetingPanel){
            meetingPanel->setConnectionState(true, QStringLiteral("会议进行中 · 等待对方加入…"));
            meetingPanel->appendSystem(QStringLiteral("已连接会议服务器，把密钥和加入链接发给对方即可开会"));
        }
    });
    connect(meetingClient, &FFMeetingClient::disconnected, this, [this](){
        if(meetingPanel){
            meetingPanel->setConnectionState(false, QStringLiteral("会议连接已断开"));
            meetingPanel->appendSystem(QStringLiteral("与会议服务器的连接已断开，请检查网络后重新发起会议"));
        }
    });
    connect(meetingClient, &FFMeetingClient::errorOccurred, this, [this](const QString& message){
        if(meetingPanel){
            meetingPanel->setConnectionState(false, QStringLiteral("会议服务器连接失败"));
            meetingPanel->appendSystem(message);
        }
    });
    connect(meetingClient, &FFMeetingClient::rosterReceived, this, [this](const QJsonArray& participants){
        if(meetingPanel){
            meetingPanel->setRoster(participants);
        }
    });
    connect(meetingClient, &FFMeetingClient::chatReceived, this, [this](const QString& from, const QString& text){
        if(meetingPanel){
            meetingPanel->appendChat(from, text);
        }
    });
    connect(meetingClient, &FFMeetingClient::audioReceived, this, [this](const QByteArray& mulaw){
        if(meetingPanel){
            meetingPanel->playGuestAudio(mulaw);
        }
    });
    connect(meetingClient, &FFMeetingClient::videoReceived, this, [this](int id, const QByteArray& jpeg){
        if(meetingPanel){
            meetingPanel->showGuestVideo(id, jpeg);
        }
    });

    QUrl viewerUrl(currentLiveViewerUrl);
    QUrl wsUrl;
    // 主持人端连 HTTP 8886 的 /ws（普通 ws，无需处理自签证书）；浏览器会议页走 HTTPS 8887 的 wss
    wsUrl.setScheme(QStringLiteral("ws"));
    wsUrl.setHost(viewerUrl.host());
    wsUrl.setPort(8886);
    wsUrl.setPath(QStringLiteral("/ws"));

    QScreen* scr = screen();
    if(scr == nullptr){
        scr = QGuiApplication::primaryScreen();
    }
    if(scr){
        const QRect avail = scr->availableGeometry();
        const QSize panelSize = meetingPanel->size();
        int x = frameGeometry().right() + 18;
        if(x + panelSize.width() > avail.right() - 16){
            x = avail.right() - panelSize.width() - 16;
        }
        x = qMax(avail.left() + 16, x);
        int y = frameGeometry().top() + 36;
        y = qBound(avail.top() + 16, y, qMax(avail.top() + 16, avail.bottom() - panelSize.height() - 16));
        meetingPanel->move(x, y);
    }
    meetingPanel->show();
    meetingPanel->raise();
    meetingActive = true;
    meetingClient->connectToRoom(wsUrl, currentLiveKey, QStringLiteral("主持人"));
}

void FFCapWindow::stopMeetingSession()
{
    pendingMeeting = false;
    meetingActive = false;
    if(meetingClient){
        meetingClient->disconnectFromRoom();
        meetingClient->deleteLater();
        meetingClient = nullptr;
    }
    if(meetingPanel){
        meetingPanel->hide();
        meetingPanel->deleteLater();
        meetingPanel = nullptr;
    }
}

// ============================================================
// 独立会议模块接口
// ============================================================
QList<QPair<QString, QString>> FFCapWindow::cameraDeviceOptions() const
{
    QList<QPair<QString, QString>> options;
    if(ui && ui->cameraComboBox){
        for(int i = 0; i < ui->cameraComboBox->count(); ++i){
            const QString data = ui->cameraComboBox->itemData(i).toString();
            if(!data.isEmpty()){
                options.append(qMakePair(ui->cameraComboBox->itemText(i), data));
            }
        }
    }
    return options;
}

QList<QPair<QString, QString>> FFCapWindow::microphoneDeviceOptions() const
{
    QList<QPair<QString, QString>> options;
    if(ui && ui->microphoneComboBox){
        for(int i = 0; i < ui->microphoneComboBox->count(); ++i){
            const QString data = ui->microphoneComboBox->itemData(i).toString();
            if(!data.isEmpty()){
                options.append(qMakePair(ui->microphoneComboBox->itemText(i), data));
            }
        }
    }
    return options;
}

void FFCapWindow::showMeetingLaunchOverlay()
{
    if(!meetingLaunchOverlay){
        meetingLaunchOverlay = new FFMeetingLaunchOverlay(this);
    }
    meetingLaunchOverlay->setGeometry(rect());
    static_cast<FFMeetingLaunchOverlay*>(meetingLaunchOverlay)->startOverlay();
    // 先把“正在打开远程会议…”画出来，再进入耗时的模块创建
    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
}

void FFCapWindow::hideMeetingLaunchOverlay()
{
    if(!meetingLaunchOverlay){
        return;
    }
    auto* overlay = static_cast<FFMeetingLaunchOverlay*>(meetingLaunchOverlay);
    if(!overlay->isVisible()){
        overlay->stopOverlay();
        return;
    }
    // 至少展示 400ms，保证转圈动画可见；若模块构造很快也不会只闪一下变成静态画面
    const qint64 left = 400 - overlay->elapsedMs();
    if(left <= 0){
        overlay->stopOverlay();
        return;
    }
    QTimer::singleShot(static_cast<int>(left), this, [this, overlay](){
        if(meetingLaunchOverlay == overlay && overlay->isVisible() && overlay->elapsedMs() >= 400){
            overlay->stopOverlay();
        }
    });
}

void FFCapWindow::openMeetingModule()
{
    if(captureState != CaptureState::Idle || !canLiveStream || !captureCtx){
        hideMeetingLaunchOverlay();
        return;
    }
    // 若主窗口之前因不在前台暂停了屏幕采集，进入会议前恢复源，保证共享的是实时桌面
    if(ui->screenCheckBox->isChecked() && screenSourceSuspended && screenWidget){
        screenSourceSuspended = false;
        evQueue->enqueue(new FFOpenSourceEvent(captureCtx, SCREEN, FFCaptureURLS::SCREEN_URL, "gdigrab"));
    }
    if(!meetingModule){
        meetingModule = new FFMeetingWindow(this, nullptr);
        connect(meetingModule, &FFMeetingWindow::closedByUser, this, [this](){
            meetingFromModule = false;
            if(meetingModule){
                meetingModule->hide();
            }
            showMainWindowFromModule();
        });
    }
    {
        QSignalBlocker blocker(ui->meetingRadioButton);
        ui->meetingRadioButton->setChecked(false);
    }
    if(!ui->captureRadioButton->isChecked()){
        ui->captureRadioButton->setChecked(true);
    }
    updateInteractiveState();
    updateResolutionLabel();
    // 独立会议模块作为额外窗口打开：不调整主界面大小和位置，也不隐藏主界面
    meetingModule->prepareSetup();
    meetingModule->show();
    meetingModule->raise();
    meetingModule->activateWindow();
    hideMeetingLaunchOverlay();
}

void FFCapWindow::showMainWindowFromModule()
{
    showMainFromBar();
    previewUploadPaused = false;
    updatePreviewActivity();
}

bool FFCapWindow::startMeetingFromModule(const QString& hostName,
                                         bool shareScreen, bool shareCamera, const QString& cameraUrl,
                                         bool shareMic, const QString& micUrl, bool shareAudio,
                                         QString* error)
{
    auto fail = [&](const QString& message) -> bool {
        if(error){
            *error = message;
        }
        return false;
    };
    if(!captureCtx){
        return fail(QStringLiteral("采集模块尚未初始化"));
    }
    if(captureState != CaptureState::Idle){
        return fail(QStringLiteral("当前正在录制或直播，请先结束当前任务后再创建会议"));
    }
    if(!canLiveStream){
        return fail(QStringLiteral("当前版本的 FFmpeg 未包含 RTMP 推流能力，无法创建会议"));
    }
    if(!shareScreen && !shareCamera){
        return fail(QStringLiteral("请至少选择共享屏幕或共享摄像头中的一项"));
    }
    if(shareCamera && cameraUrl.isEmpty()){
        return fail(QStringLiteral("未选择可用的摄像头设备"));
    }
    if(shareMic && micUrl.isEmpty()){
        return fail(QStringLiteral("未选择可用的麦克风设备"));
    }
    if(shareCamera && ui->cameraComboBox->findData(cameraUrl) < 0){
        return fail(QStringLiteral("所选摄像头已不可用，请刷新设备后重试"));
    }
    if(shareMic && ui->microphoneComboBox->findData(micUrl) < 0){
        return fail(QStringLiteral("所选麦克风已不可用，请刷新设备后重试"));
    }

    // 会议推流地址沿用主窗口的服务器地址（默认已填 rtmp://服务器:1935/live），
    // 每次创建会议自动追加随机密钥，并拼出浏览器加入地址。
    const QString liveUrl = ui->liveLineEdit->text().trimmed();
    QUrl parsed(liveUrl);
    if(!parsed.isValid() || parsed.host().isEmpty()
            || parsed.scheme().toLower() != QStringLiteral("rtmp")){
        return fail(QStringLiteral("推流地址需要是 rtmp:// 地址（默认已填好会议服务器地址）"));
    }
    QString path = parsed.path();
    while(path.endsWith(QChar('/'))){
        path.chop(1);
    }
    if(path.isEmpty()){
        path = QStringLiteral("/live");
    }
    if(!path.endsWith(QStringLiteral("/live"))){
        return fail(QStringLiteral("推流地址请填写到 /live 为止，例如 rtmp://服务器IP:1935/live"));
    }
    const QString rawKey = generateLiveKey();
    QUrl finalParsed = parsed;
    finalParsed.setPath(path + QStringLiteral("/") + rawKey);
    const QString finalUrl = finalParsed.toString(QUrl::FullyEncoded);

    currentLiveKey = rawKey;
    currentLiveViewerUrl = QStringLiteral("https://%1:8887/meeting.html").arg(parsed.host());
    currentLiveDirectUrl = QStringLiteral("http://%1:8888/live/%2/").arg(parsed.host(), rawKey);

    // 按模块选择配置输入源（复选框的 toggled 会自动打开/关闭对应采集源）
    if(shareScreen && screenSourceSuspended && screenWidget){
        screenSourceSuspended = false;
        evQueue->enqueue(new FFOpenSourceEvent(captureCtx, SCREEN, FFCaptureURLS::SCREEN_URL, "gdigrab"));
    }
    if(ui->screenCheckBox->isChecked() != shareScreen){
        ui->screenCheckBox->setChecked(shareScreen);
    }
    if(shareCamera){
        const int idx = ui->cameraComboBox->findData(cameraUrl);
        if(idx >= 0 && ui->cameraComboBox->currentIndex() != idx){
            ui->cameraComboBox->setCurrentIndex(idx);
        }
    }
    if(ui->cameraCheckBox->isChecked() != shareCamera){
        ui->cameraCheckBox->setChecked(shareCamera);
    }
    if(shareMic){
        const int idx = ui->microphoneComboBox->findData(micUrl);
        if(idx >= 0 && ui->microphoneComboBox->currentIndex() != idx){
            ui->microphoneComboBox->setCurrentIndex(idx);
        }
    }
    if(ui->microphoneCheckBox->isChecked() != shareMic){
        ui->microphoneCheckBox->setChecked(shareMic);
    }
    if(ui->audioCheckBox->isChecked() != shareAudio){
        ui->audioCheckBox->setChecked(shareAudio);
    }

    QStringList parts;
    if(shareScreen){
        parts << QStringLiteral("屏幕");
    }
    if(shareCamera){
        parts << QStringLiteral("摄像头（%1）").arg(ui->cameraComboBox->currentText());
    }
    if(shareMic){
        parts << QStringLiteral("麦克风（%1）").arg(ui->microphoneComboBox->currentText());
    }
    if(shareAudio){
        parts << QStringLiteral("电脑声音");
    }
    meetingShareSummaryValue = parts.join(QStringLiteral(" + "));
    meetingHostNameValue = hostName.trimmed().isEmpty()
            ? QStringLiteral("主持人") : hostName.trimmed().left(16);
    // 记录会议中可随时开启的默认设备，即使创建会议时没有勾选摄像头/麦克风
    meetingCameraUrlValue = shareCamera ? cameraUrl : currentCameraUrl();
    meetingMicUrlValue = shareMic ? micUrl : currentMicrophoneUrl();
    meetingShareScreenActive = shareScreen;
    meetingShareCameraActive = shareCamera;
    meetingShareMicActive = shareMic;
    meetingShareAudioActive = shareAudio;
    meetingFromModule = true;
    if(error){
        error->clear();
    }

    captureState = CaptureState::Recording;
    updateCaptureUI();
    // 源打开事件与开始事件按队列串行执行，开始事件排在所有源打开事件之后
    evQueue->enqueue(new FFStartEvent(captureCtx, finalUrl.toStdString(), "flv"));
    return true;
}

void FFCapWindow::endMeetingFromModule()
{
    meetingFromModule = false;
    stopCapture();
}

QString FFCapWindow::meetingDisplayKey() const
{
    return formatLiveKey(currentLiveKey);
}

QString FFCapWindow::meetingRawKey() const
{
    return currentLiveKey;
}

QString FFCapWindow::meetingJoinUrl() const
{
    return currentLiveViewerUrl;
}

QString FFCapWindow::meetingShareSummary() const
{
    return meetingShareSummaryValue;
}

QString FFCapWindow::meetingHostName() const
{
    return meetingHostNameValue;
}

void FFCapWindow::refreshMeetingShareSummary()
{
    const QString camName = ui->cameraComboBox->currentText();
    const QString micName = ui->microphoneComboBox->currentText();
    QStringList parts;
    if(meetingShareScreenActive){
        parts << QStringLiteral("屏幕");
    }
    if(meetingShareCameraActive){
        parts << QStringLiteral("摄像头（%1）").arg(camName.isEmpty() ? QStringLiteral("默认") : camName);
    }
    if(meetingShareMicActive){
        parts << QStringLiteral("麦克风（%1）").arg(micName.isEmpty() ? QStringLiteral("默认") : micName);
    }
    if(meetingShareAudioActive){
        parts << QStringLiteral("电脑声音");
    }
    meetingShareSummaryValue = parts.isEmpty()
            ? QStringLiteral("仅语音") : parts.join(QStringLiteral(" + "));
}

bool FFCapWindow::setMeetingMicEnabled(bool enabled)
{
    if(!meetingFromModule || captureState != CaptureState::Recording || !captureCtx){
        return false;
    }
    if(ui->microphoneCheckBox->isChecked() != enabled){
        if(enabled){
            if(currentMicrophoneUrl().isEmpty() && !meetingMicUrlValue.isEmpty()){
                const int idx = ui->microphoneComboBox->findData(meetingMicUrlValue);
                if(idx >= 0){
                    ui->microphoneComboBox->setCurrentIndex(idx);
                }
            }
            if(currentMicrophoneUrl().isEmpty()){
                return false;
            }
        }
        // 复用主界面复选框的开关逻辑，触发采集队列打开/关闭麦克风源
        ui->microphoneCheckBox->setChecked(enabled);
        if(ui->microphoneCheckBox->isChecked() != enabled){
            return false;
        }
    }
    meetingShareMicActive = enabled;
    refreshMeetingShareSummary();
    return true;
}

bool FFCapWindow::setMeetingCameraEnabled(bool enabled)
{
    if(!meetingFromModule || captureState != CaptureState::Recording || !captureCtx){
        return false;
    }
    if(ui->cameraCheckBox->isChecked() != enabled){
        if(enabled){
            if(currentCameraUrl().isEmpty() && !meetingCameraUrlValue.isEmpty()){
                const int idx = ui->cameraComboBox->findData(meetingCameraUrlValue);
                if(idx >= 0){
                    ui->cameraComboBox->setCurrentIndex(idx);
                }
            }
            if(currentCameraUrl().isEmpty()){
                return false;
            }
        }
        // 复用主界面复选框的开关逻辑，触发采集队列打开/关闭摄像头源
        ui->cameraCheckBox->setChecked(enabled);
        if(ui->cameraCheckBox->isChecked() != enabled){
            return false;
        }
    }
    meetingShareCameraActive = enabled;
    refreshMeetingShareSummary();
    return true;
}

bool FFCapWindow::showLiveKeyDialog(const QString& rawKey, const QString& viewerUrl, const QString& directUrl)
{
    const QString displayKey = formatLiveKey(rawKey);

    FFThemeDialog dlg(this);
    dlg.setDialogTitle(QStringLiteral("直播密钥已生成"), QStringLiteral("钥"));
    dlg.setMinimumWidth(640);

    dlg.addCaption(QStringLiteral("本次直播专属密钥（每次开播自动生成，仅本次直播有效）"));

    // 密钥展示卡片：等宽大字号，可直接选中复制
    auto* keyBox = new QFrame(&dlg);
    keyBox->setObjectName(QStringLiteral("liveKeyBox"));
    keyBox->setStyleSheet(QStringLiteral(
        "QFrame#liveKeyBox{background:#f6f1e7;border:2px dashed #c8b9a5;border-radius:14px;}"));
    auto* keyBoxLayout = new QVBoxLayout(keyBox);
    keyBoxLayout->setContentsMargins(14, 12, 14, 12);
    auto* keyLabel = new QLabel(displayKey, keyBox);
    keyLabel->setAlignment(Qt::AlignCenter);
    keyLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    keyLabel->setCursor(Qt::IBeamCursor);
    keyLabel->setStyleSheet(QStringLiteral(
        "QLabel{color:#c8431a;font-family:'Consolas','Microsoft YaHei';font-size:26pt;"
        "font-weight:700;letter-spacing:3px;background:transparent;}"));
    keyBoxLayout->addWidget(keyLabel);
    dlg.contentLayout()->addWidget(keyBox);

    dlg.addCaption(QStringLiteral("观众打开观看页，输入上面的 12 位密钥即可观看："));

    auto* viewerLabel = dlg.addMessage(viewerUrl, true);
    viewerLabel->setStyleSheet(QStringLiteral(
        "QLabel{color:#2b2118;font-size:13pt;font-weight:700;}"));

    auto* directLabel = dlg.addCaption(QStringLiteral("直接播放地址（含密钥路径，请勿公开）：%1").arg(directUrl));
    directLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    directLabel->setCursor(Qt::IBeamCursor);

    dlg.setStatusText(QStringLiteral("密钥仅本次直播有效，停止直播后自动失效。"));

    auto* copyKeyBtn = dlg.addButton(QStringLiteral("复制密钥"));
    auto* copyAllBtn = dlg.addButton(QStringLiteral("复制观看信息"));
    auto* cancelBtn = dlg.addButton(QStringLiteral("取消"));
    auto* startBtn = dlg.addButton(QStringLiteral("开始倒计时"), true);
    startBtn->setDefault(true);

    connect(copyKeyBtn, &QPushButton::clicked, &dlg, [&dlg, displayKey](){
        QApplication::clipboard()->setText(displayKey);
        dlg.setStatusText(QStringLiteral("✓ 已复制密钥到剪贴板，可以发给观众了。"), true);
    });
    connect(copyAllBtn, &QPushButton::clicked, &dlg, [&dlg, displayKey, viewerUrl, directUrl](){
        QApplication::clipboard()->setText(QStringLiteral("直播密钥：%1\n观看页：%2\n直接播放：%3")
                                           .arg(displayKey, viewerUrl, directUrl));
        dlg.setStatusText(QStringLiteral("✓ 已复制密钥、观看页和直接播放地址。"), true);
    });
    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(startBtn, &QPushButton::clicked, &dlg, &QDialog::accept);

    return dlg.exec() == QDialog::Accepted;
}

bool FFCapWindow::showMeetingKeyDialog(const QString& rawKey, const QString& joinUrl, const QString& directUrl)
{
    const QString displayKey = formatLiveKey(rawKey);

    FFThemeDialog dlg(this);
    dlg.setDialogTitle(QStringLiteral("远程会议已创建"), QStringLiteral("会"));
    dlg.setMinimumWidth(660);

    dlg.addCaption(QStringLiteral("本次会议专属密钥（每次发起自动生成，仅本次会议有效）"));

    auto* keyBox = new QFrame(&dlg);
    keyBox->setObjectName(QStringLiteral("meetingKeyBox"));
    keyBox->setStyleSheet(QStringLiteral(
        "QFrame#meetingKeyBox{background:#f6f1e7;border:2px dashed #c8b9a5;border-radius:14px;}"));
    auto* keyBoxLayout = new QVBoxLayout(keyBox);
    keyBoxLayout->setContentsMargins(14, 12, 14, 12);
    auto* keyLabel = new QLabel(displayKey, keyBox);
    keyLabel->setAlignment(Qt::AlignCenter);
    keyLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    keyLabel->setCursor(Qt::IBeamCursor);
    keyLabel->setStyleSheet(QStringLiteral(
        "QLabel{color:#c8431a;font-family:'Consolas','Microsoft YaHei';font-size:26pt;"
        "font-weight:700;letter-spacing:3px;background:transparent;}"));
    keyBoxLayout->addWidget(keyLabel);
    dlg.contentLayout()->addWidget(keyBox);

    dlg.addCaption(QStringLiteral("对方打开会议页，输入上面的 12 位密钥即可加入："));

    auto* joinLabel = dlg.addMessage(joinUrl, true);
    joinLabel->setStyleSheet(QStringLiteral(
        "QLabel{color:#2b2118;font-size:13pt;font-weight:700;}"));

    auto* flowHint = dlg.addCaption(QStringLiteral(
            "对方加入后能看到你的屏幕/摄像头；在右侧勾选“麦克风”或“桌面音频”后，对方还能听到你的声音。"
            "对方也可以开麦、开摄像头、发文字；你会在会议面板看到对方画面和消息、听到对方声音。"));
    flowHint->setWordWrap(true);

    auto* directLabel = dlg.addCaption(QStringLiteral("直接播放地址（含密钥路径，请勿公开）：%1").arg(directUrl));
    directLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    directLabel->setCursor(Qt::IBeamCursor);

    dlg.setStatusText(QStringLiteral("密钥仅本次会议有效，结束会议后自动失效。"));

    auto* copyKeyBtn = dlg.addButton(QStringLiteral("复制密钥"));
    auto* copyAllBtn = dlg.addButton(QStringLiteral("复制加入信息"));
    auto* cancelBtn = dlg.addButton(QStringLiteral("取消"));
    auto* startBtn = dlg.addButton(QStringLiteral("开始倒计时"), true);
    startBtn->setDefault(true);

    connect(copyKeyBtn, &QPushButton::clicked, &dlg, [&dlg, displayKey](){
        QApplication::clipboard()->setText(displayKey);
        dlg.setStatusText(QStringLiteral("✓ 已复制密钥到剪贴板，可以发给对方了。"), true);
    });
    connect(copyAllBtn, &QPushButton::clicked, &dlg, [&dlg, displayKey, joinUrl](){
        QApplication::clipboard()->setText(QStringLiteral("远程会议\n会议密钥：%1\n加入链接：%2\n\n打开链接，输入会议密钥并点击“加入会议”。")
                                           .arg(displayKey, joinUrl));
        dlg.setStatusText(QStringLiteral("✓ 已复制会议密钥和加入链接。"), true);
    });
    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(startBtn, &QPushButton::clicked, &dlg, &QDialog::accept);

    return dlg.exec() == QDialog::Accepted;
}

void FFCapWindow::beginCountdown(const QString &url, const QString &format)
{
    pendingUrl = url;
    pendingFormat = format;
    countdownRemaining = 3;
    captureState = CaptureState::Countdown;
    updateCaptureUI();
    updateInteractiveState();
    if(countdownOverlay){
        countdownOverlay->showCountdown(countdownRemaining);
    }
    countdownTimer->start();
}

void FFCapWindow::onCountdownTick()
{
    if(captureState != CaptureState::Countdown){
        countdownTimer->stop();
        return;
    }
    --countdownRemaining;
    if(countdownRemaining > 0){
        if(countdownOverlay){
            countdownOverlay->setCountdown(countdownRemaining);
        }
        updateCaptureUI();
    }
    else{
        finishCountdown();
    }
}

void FFCapWindow::finishCountdown()
{
    countdownTimer->stop();
    if(countdownOverlay){
        countdownOverlay->hideOverlay();
    }
    const QString url = pendingUrl;
    const QString format = pendingFormat;
    pendingUrl.clear();
    pendingFormat.clear();
    if(!captureCtx || url.isEmpty()){
        captureState = CaptureState::Idle;
        updateCaptureUI();
        return;
    }
    // 先让倒计时圆牌从桌面消失，等抓屏刷新几帧后再真正开始录制，
    // 避免录出的开头几帧带进倒计时悬浮窗
    QTimer::singleShot(160, this, [this, url, format](){
        if(captureState != CaptureState::Countdown || captureCtx == nullptr){
            return;
        }
        captureState = CaptureState::Recording;
        updateCaptureUI();
        evQueue->enqueue(new FFStartEvent(captureCtx, url.toStdString(), format.toStdString()));
        if(pendingMeeting){
            pendingMeeting = false;
            startMeetingSession();
        }
    });
}

void FFCapWindow::cancelCountdown()
{
    if(countdownTimer){
        countdownTimer->stop();
    }
    if(countdownOverlay){
        countdownOverlay->hideOverlay();
    }
    pendingUrl.clear();
    pendingFormat.clear();
    pendingMeeting = false;
    currentLiveKey.clear();
    currentLiveViewerUrl.clear();
    currentLiveDirectUrl.clear();
    stopMeetingSession();
    captureState = CaptureState::Idle;
    updateCaptureUI();
}

void FFCapWindow::closeEvent(QCloseEvent *event)
{
    if(captureState == CaptureState::Countdown){
        cancelCountdown();
    }
    if(countdownOverlay){
        countdownOverlay->hideOverlay();
    }
    if(recordBar){
        recordBar->hideBar();
    }
    QWidget::closeEvent(event);
}

void FFCapWindow::updateResolutionLabel()
{
    if(ui->meetingRadioButton->isChecked()){
        ui->resolutionLabel->setText(QStringLiteral("会议 1920 × 1080 · 30 FPS"));
        return;
    }
    if(ui->liveRadioButton->isChecked()){
        // 推流按 1920x1080@30、约 1.8Mbps 输出，在约 3Mbps 公网带宽内兼顾清晰度与流畅度
        ui->resolutionLabel->setText(QStringLiteral("推流 1920 × 1080 · 30 FPS"));
        return;
    }
    QString text = QStringLiteral("输出 1920 × 1080 · 60 FPS");
    // 屏幕单源录制按屏幕原始物理分辨率输出（不缩放，文字逐像素清晰），60fps 恒定帧率
    if(ui->screenCheckBox->isChecked() && !ui->cameraCheckBox->isChecked() && !ui->videoCheckBox->isChecked()){
        if(QScreen* screen = QGuiApplication::primaryScreen()){
            const qreal dpr = screen->devicePixelRatio();
            const int w = qRound(screen->geometry().width() * dpr) & ~1;
            const int h = qRound(screen->geometry().height() * dpr) & ~1;
            if(w >= 2 && h >= 2){
                text = QStringLiteral("输出 %1 × %2 · 60 FPS（屏幕原生）").arg(w).arg(h);
            }
        }
    }
    ui->resolutionLabel->setText(text);
}

void FFCapWindow::showStartupError(const QString &message)
{
    ui->previewInfoLabel->setText(QStringLiteral("无法开始"));
    FFThemeDialog::showWarning(this, QStringLiteral("无法开始"), message);
}

QString FFCapWindow::defaultCapturePath() const
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if(dir.isEmpty()){
        dir = QDir(QDir::homePath()).filePath(QStringLiteral("Downloads"));
    }
    return QDir::toNativeSeparators(QDir(dir).filePath(QStringLiteral("capture.mp4")));
}

void FFCapWindow::setCaptureProcessTime(int64_t seconds)
{
    int64_t hours = seconds / 3600;
    seconds %= 3600;

    int64_t minutes = seconds / 60;
    seconds %= 60;

    ui->captureProcessTimeLabel->setText(
                QString("%1:%2:%3")
                .arg(hours, 2, 10, QChar('0'))
                .arg(minutes, 2, 10, QChar('0'))
                .arg(seconds, 2, 10, QChar('0'))
                );
    if(recordBar){
        recordBar->setElapsed(ui->captureProcessTimeLabel->text());
    }
}

void FFCapWindow::updateRecordBar()
{
    if(recordBar == nullptr){
        return;
    }
    if(captureState == CaptureState::Idle){
        recordBar->hideBar();
        return;
    }
    if(meetingFromModule){
        // 独立会议模块自带结束会议/计时，不显示主界面的录制悬浮条
        recordBar->hideBar();
        return;
    }
    if(captureState == CaptureState::Countdown){
        recordBar->showCountdown(countdownRemaining);
        return;
    }
    const bool meeting = ui->meetingRadioButton->isChecked();
    const bool live = !ui->captureRadioButton->isChecked() && !meeting;
    recordBar->showRecording(captureState == CaptureState::Paused, live, meeting);
    recordBar->setElapsed(ui->captureProcessTimeLabel->text());
}

void FFCapWindow::togglePause()
{
    if(captureCtx == nullptr){
        return;
    }
    if(captureState == CaptureState::Recording){
        // 暂停
        captureState = CaptureState::Paused;
        updateCaptureUI();
        evQueue->enqueue(new FFPauseEvent(captureCtx));
    }
    else if(captureState == CaptureState::Paused){
        // 继续
        captureState = CaptureState::Recording;
        updateCaptureUI();
        evQueue->enqueue(new FFPauseEvent(captureCtx));
    }
}

void FFCapWindow::stopCapture()
{
    if(captureState == CaptureState::Idle || !captureCtx){
        return;
    }
    if(captureState == CaptureState::Countdown){
        // 倒计时阶段点停止 = 取消本次录制
        cancelCountdown();
        return;
    }

    captureState = CaptureState::Idle;
    ui->captureProcessTimeLabel->setText("00:00:00");
    currentLiveKey.clear();
    currentLiveViewerUrl.clear();
    currentLiveDirectUrl.clear();
    meetingFromModule = false;
    stopMeetingSession();
    updateCaptureUI();

    evQueue->enqueue(new FFStopEvent(captureCtx));
}

void FFCapWindow::showMainFromBar()
{
    if(isMinimized()){
        showNormal();
    }
    if(!isVisible()){
        show();
    }
    raise();
    activateWindow();
#ifdef Q_OS_WIN
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    ShowWindow(hwnd, SW_RESTORE);
    SetForegroundWindow(hwnd);
#endif
}

void FFCapWindow::setStackOrder(FFRenderWidget *widget1, FFRenderWidget *widget2)
{
    if (widget1 && widget2) {
        widget1->setStackNumber(3);
        widget2->setStackNumber(2);
        overlayNumbers[2] = widget1->getType();
        overlayNumbers[1] = widget2->getType();
    }
    else if (widget1) {
        widget1->setStackNumber(2);
        overlayNumbers[2] = widget1->getType();
        overlayNumbers[1] = -1;
    }
    else if (widget2) {
        widget2->setStackNumber(2);
        overlayNumbers[2] = widget2->getType();
        overlayNumbers[1] = -1;
    }
}

void FFCapWindow::on_startBtn_clicked()
{
    if(!captureCtx){
        return;
    }

    if(captureState == CaptureState::Idle){
        // 若之前因窗口不在前台而暂停了屏幕采集，先恢复；仍处于后台时不允许开始，避免录出空画面
        updatePreviewActivity();
        if(screenSourceSuspended && ui->screenCheckBox->isChecked()){
            return;
        }
        // 没有画面输入源时直接提示，避免生成黑屏/空视频
        if(!ui->screenCheckBox->isChecked() && !ui->cameraCheckBox->isChecked() && !ui->videoCheckBox->isChecked()){
            showStartupError(QStringLiteral("请先选择至少一个画面输入源（显示器采集 / 摄像头 / 视频文件）"));
            return;
        }

        std::string url, format;
        pendingMeeting = false;
        const bool meetingMode = ui->meetingRadioButton->isChecked();
        if(ui->captureRadioButton->isChecked()){
            QString path = ui->captureLineEdit->text().trimmed();
            if(path.isEmpty()){
                showStartupError(QStringLiteral("请先选择录制文件的保存路径"));
                return;
            }
            // 相对路径统一转为绝对路径，避免受进程工作目录影响
            QString absPath = QFileInfo(path).absoluteFilePath();
            if(QFileInfo(absPath).isDir()){
                showStartupError(QStringLiteral("保存路径是一个文件夹，请填写完整的文件名（例如 capture.mp4）"));
                return;
            }
            if(QFileInfo(absPath).suffix().isEmpty()){
                absPath += QStringLiteral(".mp4");
            }
            QDir dir = QFileInfo(absPath).absoluteDir();
            if(!dir.exists() && !dir.mkpath(QStringLiteral("."))){
                showStartupError(QStringLiteral("无法创建保存目录：%1").arg(QDir::toNativeSeparators(dir.absolutePath())));
                return;
            }
            const QString nativePath = QDir::toNativeSeparators(absPath);
            ui->captureLineEdit->setText(nativePath);
            ui->captureLineEdit->setCursorPosition(0);
            url = absPath.toStdString();
            format = "mp4";
        }
        else{
            const QString liveUrl = ui->liveLineEdit->text().trimmed();
            if(liveUrl.isEmpty()){
                showStartupError(QStringLiteral("请先填写推流地址"));
                return;
            }
            const QString scheme = liveUrl.section(QStringLiteral("://"), 0, 0).trimmed().toLower();
            const bool hasScheme = liveUrl.contains(QStringLiteral("://"));
            QString urlFormat;
            QString requiredProtocol = scheme;
            if(!hasScheme){
                showStartupError(QStringLiteral("推流地址格式不正确。\n支持：rtmp://、rtmps://、srt://、rtsp://\n例如：rtmp://服务器IP:1935/live/test"));
                return;
            }
            if(scheme == QStringLiteral("rtmp") || scheme == QStringLiteral("rtmps")
                    || scheme == QStringLiteral("rtmpt") || scheme == QStringLiteral("rtmpte")
                    || scheme == QStringLiteral("rtmpts")){
                urlFormat = QStringLiteral("flv");
                requiredProtocol = QStringLiteral("rtmp"); // rtmp 协议族（rtmps/rtmpt 等复用 rtmp 实现）
            }
            else if(scheme == QStringLiteral("srt")){
                urlFormat = QStringLiteral("mpegts");
                requiredProtocol = QStringLiteral("srt");
            }
            else if(scheme == QStringLiteral("rtsp") || scheme == QStringLiteral("rtsps")){
                urlFormat = QStringLiteral("rtsp");
                requiredProtocol = QStringLiteral("rtsp");
            }
            else{
                showStartupError(QStringLiteral("不支持的推流地址：%1://\n支持：rtmp://、rtmps://、srt://、rtsp://\n例如：rtmp://服务器IP:1935/live/test").arg(scheme));
                return;
            }
            const bool protocolOk = (requiredProtocol == QStringLiteral("rtsp"))
                    ? FFMuxer::outputFormatSupported("rtsp")
                    : (FFMuxer::protocolSupported(requiredProtocol.toLatin1().constData())
                       || (requiredProtocol == QStringLiteral("rtmp") && FFMuxer::protocolSupported("rtmps")));
            if(!protocolOk || !FFMuxer::outputFormatSupported(urlFormat.toLatin1().constData())){
                showStartupError(QStringLiteral("当前版本的 FFmpeg 未包含 %1 推流能力，无法直播推流。\n请切换为“本地录制”，或改用带网络协议的 FFmpeg 构建。")
                                 .arg(scheme.toUpper()));
                return;
            }
            const bool isRtmpFamily = (scheme == QStringLiteral("rtmp") || scheme == QStringLiteral("rtmps")
                    || scheme == QStringLiteral("rtmpt") || scheme == QStringLiteral("rtmpte")
                    || scheme == QStringLiteral("rtmpts"));
            const bool isRtspFamily = (scheme == QStringLiteral("rtsp") || scheme == QStringLiteral("rtsps"));
            if(isRtmpFamily || isRtspFamily){
                // 推流地址只填到 /live，开始直播时自动生成随机密钥并追加到路径末尾；
                // 观众必须在观看页输入密钥，服务器上只有知道密钥才能打开对应流。
                QUrl parsed(liveUrl);
                if(!parsed.isValid() || parsed.host().isEmpty()){
                    showStartupError(QStringLiteral("推流地址格式不正确，请填写到 /live 为止，例如：\nrtmp://服务器IP:1935/live"));
                    return;
                }
                QString path = parsed.path();
                while(path.endsWith(QChar('/'))){
                    path.chop(1);
                }
                if(path.isEmpty()){
                    path = QStringLiteral("/live");
                }
                else if(!path.endsWith(QStringLiteral("/live"))){
                    showStartupError(QStringLiteral("推流地址请填写到 /live 为止，不要带流名，例如：\n%1\n开始直播时会自动追加本次随机密钥。")
                                     .arg(QStringLiteral("rtmp://服务器IP:1935/live?user=publisher&pass=推流密码")));
                    return;
                }
                const QString rawKey = generateLiveKey();
                // 密钥追加到路径末尾，query 中的推流账号密码保持在 ? 之后
                QUrl finalParsed = parsed;
                finalParsed.setPath(path + QStringLiteral("/") + rawKey);
                const QString finalUrl = finalParsed.toString(QUrl::FullyEncoded);
                currentLiveKey = rawKey;
                currentLiveDirectUrl = QStringLiteral("http://%1:8888/live/%2/").arg(parsed.host(), rawKey);
                if(meetingMode){
                    currentLiveViewerUrl = QStringLiteral("https://%1:8887/meeting.html").arg(parsed.host());
                    if(!showMeetingKeyDialog(rawKey, currentLiveViewerUrl, currentLiveDirectUrl)){
                        currentLiveKey.clear();
                        currentLiveViewerUrl.clear();
                        currentLiveDirectUrl.clear();
                        return;
                    }
                    pendingMeeting = true;
                }
                else{
                    currentLiveViewerUrl = QStringLiteral("http://%1:8886/").arg(parsed.host());
                    if(!showLiveKeyDialog(rawKey, currentLiveViewerUrl, currentLiveDirectUrl)){
                        currentLiveKey.clear();
                        currentLiveViewerUrl.clear();
                        currentLiveDirectUrl.clear();
                        return;
                    }
                    pendingMeeting = false;
                }
                url = finalUrl.toStdString();
            }
            else{
                if(meetingMode){
                    showStartupError(QStringLiteral("远程会议仅支持 RTMP/RTSP 推流地址，请使用默认的 rtmp:// 地址"));
                    return;
                }
                // SRT 等带查询参数的协议不支持自动追加路径，按用户填写的完整地址推流
                currentLiveKey.clear();
                currentLiveViewerUrl.clear();
                currentLiveDirectUrl.clear();
                url = liveUrl.toStdString();
            }
            format = urlFormat.toStdString();
        }

        // 校验通过后进入 3 秒倒计时，倒计时结束再真正开始录制/推流
        beginCountdown(QString::fromStdString(url), QString::fromStdString(format));
    }
    else if(captureState == CaptureState::Recording || captureState == CaptureState::Paused){
        togglePause();
    }
}

void FFCapWindow::on_cameraCheckBox_toggled(bool checked)
{
    if(checked){
        if(!hasCameraDevices || currentCameraUrl().isEmpty()){
            const QSignalBlocker blocker(ui->cameraCheckBox);
            ui->cameraCheckBox->setChecked(false);
            ui->previewInfoLabel->setText(QStringLiteral("未检测到可用的摄像头设备"));
            return;
        }
        openCameraSource();
    }
    else{
        closeCameraSource();
    }
    updateSourceSummary();
}

void FFCapWindow::on_cameraComboBox_currentIndexChanged(int index)
{
    Q_UNUSED(index);
    if(!ui->cameraCheckBox->isChecked()){
        return;
    }

    QPoint oldPos;
    bool hasOldPos = false;
    if(cameraWidget){
        oldPos = cameraWidget->pos();
        hasOldPos = true;
        closeCameraSource();
    }

    if(currentCameraUrl().isEmpty()){
        const QSignalBlocker blocker(ui->cameraCheckBox);
        ui->cameraCheckBox->setChecked(false);
    }
    else{
        openCameraSource();
        if(cameraWidget && hasOldPos){
            cameraWidget->move(oldPos);
        }
    }
    updateSourceSummary();
}

void FFCapWindow::on_microphoneComboBox_currentIndexChanged(int index)
{
    Q_UNUSED(index);
    if(!ui->microphoneCheckBox->isChecked() || !captureCtx){
        return;
    }
    evQueue->enqueue(new FFCloseSourceEvent(captureCtx, MICROPHONE));
    const QString url = currentMicrophoneUrl();
    if(url.isEmpty()){
        const QSignalBlocker blocker(ui->microphoneCheckBox);
        ui->microphoneCheckBox->setChecked(false);
    }
    else{
        evQueue->enqueue(new FFOpenSourceEvent(captureCtx, MICROPHONE, url.toStdString(), "dshow"));
    }
    updateSourceSummary();
}
void FFCapWindow::on_screenCheckBox_toggled(bool checked)
{
    if(!captureCtx){
        return;
    }
    if(checked){
        screenSourceSuspended = false;
        if(screenWidget == nullptr){
            screenWidget = new FFRenderWidget(vFilter,SCREEN,ui->GLRenderWidget);
            screenWidget->setVisible(true);
            const bool primary = renderWidgetSet.isEmpty();
            renderWidgetSet.insert(screenWidget);
            placeNewPreview(screenWidget, primary);
            adjustStatckNumber(SCREEN);
            updatePreviewInteractivity();

            FFEvent* openSourceEv = new FFOpenSourceEvent(captureCtx,SCREEN,FFCaptureURLS::SCREEN_URL,"gdigrab");
            evQueue->enqueue(openSourceEv);
        }
    }
    else{
        const bool wasSuspended = screenSourceSuspended;
        screenSourceSuspended = false;
        if(screenWidget){
            auto iter = renderWidgetSet.find(screenWidget);
            if(iter != renderWidgetSet.end()){
                renderWidgetSet.erase(iter);
            }
            screenWidget->setFilterPos(0,0,0,0);
            delete screenWidget;
            screenWidget = nullptr;
            updatePreviewInteractivity();

            if(!wasSuspended){
                FFEvent* closeSourceEv = new FFCloseSourceEvent(captureCtx,SCREEN);
                evQueue->enqueue(closeSourceEv);
            }
        }
    }
    updateSourceSummary();
    updatePreviewActivity();
}

void FFCapWindow::on_videoCheckBox_toggled(bool checked)
{
    if(!captureCtx){
        return;
    }
    if(checked){
        QString filePath = QFileDialog::getOpenFileName(this,"选择视频文件",QDir::homePath(), "视频文件 (*.mp4 *.flv *.ts *.mkv *.avi);;所有文件 (*)");
        if (filePath.isEmpty()) {
            ui->videoCheckBox->setChecked(false);
        }
        else{
            if(videoWidget == nullptr){
                videoWidget = new FFRenderWidget(vFilter,VIDEO,ui->GLRenderWidget);
                videoWidget->setVisible(true);
                const bool primary = renderWidgetSet.isEmpty();
                renderWidgetSet.insert(videoWidget);
                placeNewPreview(videoWidget, primary);
                adjustStatckNumber(VIDEO);
                updatePreviewInteractivity();

                videoFileName = QFileInfo(filePath).fileName();
                std::string format =  QFileInfo(filePath).suffix().toLower().toStdString();
                FFEvent* openSourceEv = new FFOpenSourceEvent(captureCtx,VIDEO,filePath.toStdString(),format);
                evQueue->enqueue(openSourceEv);
            }
        }
    }
    else{
        if(videoWidget){
            auto iter = renderWidgetSet.find(videoWidget);
            if(iter != renderWidgetSet.end()){
                renderWidgetSet.erase(iter);
            }
            videoWidget->setFilterPos(0,0,0,0);
            delete videoWidget;
            videoWidget = nullptr;
            videoFileName.clear();
            updatePreviewInteractivity();

            FFEvent* closeSourceEv = new FFCloseSourceEvent(captureCtx,VIDEO);
            evQueue->enqueue(closeSourceEv);
        }
    }
    updateSourceSummary();
}


void FFCapWindow::on_microphoneCheckBox_toggled(bool checked)
{
    if(!captureCtx){
        return;
    }
    if(checked){
        const QString url = currentMicrophoneUrl();
        if(url.isEmpty()){
            const QSignalBlocker blocker(ui->microphoneCheckBox);
            ui->microphoneCheckBox->setChecked(false);
            ui->previewInfoLabel->setText(QStringLiteral("未检测到可用的麦克风设备"));
            return;
        }
        evQueue->enqueue(new FFOpenSourceEvent(captureCtx,MICROPHONE,url.toStdString(),"dshow"));
    }
    else{
        evQueue->enqueue(new FFCloseSourceEvent(captureCtx,MICROPHONE));
    }
    updateSourceSummary();
}

void FFCapWindow::on_audioCheckBox_toggled(bool checked)
{
    if(!captureCtx){
        return;
    }
    if(checked){
        FFEvent* openSourceEv = new FFOpenSourceEvent(captureCtx,AUDIO,FFCaptureURLS::AUDIO_URL,"dshow");
        evQueue->enqueue(openSourceEv);
    }
    else{
        FFEvent* closeSourceEv = new FFCloseSourceEvent(captureCtx,AUDIO);
        evQueue->enqueue(closeSourceEv);
    }
    updateSourceSummary();
}

void FFCapWindow::on_stopBtn_clicked()
{
    stopCapture();
}

void FFCapWindow::on_browseBtn_clicked()
{
    const QString current = ui->captureLineEdit->text().trimmed();
    QString filePath = QFileDialog::getSaveFileName(this,
                                                    QStringLiteral("选择录制文件保存位置"),
                                                    current.isEmpty() ? QDir::homePath() + QStringLiteral("/capture.mp4") : current,
                                                    QStringLiteral("MP4 视频 (*.mp4)"));
    if(filePath.isEmpty()){
        return;
    }
    if(QFileInfo(filePath).suffix().isEmpty()){
        filePath += QStringLiteral(".mp4");
    }
    ui->captureLineEdit->setText(QDir::toNativeSeparators(filePath));
}

void FFCapWindow::on_refreshDevicesBtn_clicked()
{
    refreshDeviceList();
    ui->previewInfoLabel->setText(QStringLiteral("正在扫描设备…"));
}

void FFCapWindow::on_captureRadioButton_toggled(bool checked)
{
    Q_UNUSED(checked);
    updateInteractiveState();
    updateResolutionLabel();
}

void FFCapWindow::on_liveRadioButton_toggled(bool checked)
{
    if(!checked){
        updateInteractiveState();
        updateResolutionLabel();
        return;
    }
    if(!canLiveStream){
        const QSignalBlocker blocker(ui->liveRadioButton);
        ui->liveRadioButton->setChecked(false);
        ui->captureRadioButton->setChecked(true);
        FFThemeDialog::showInfo(this, QStringLiteral("直播推流不可用"),
                                 QStringLiteral("当前版本使用的 FFmpeg 未包含可用的网络推流协议，暂不支持直播推流，已保持“本地录制”模式。"));
        updateInteractiveState();
        updateResolutionLabel();
        return;
    }
    // 推流地址在实际点击“开始”时再校验，选择“直播推流”本身不再被特定 URL 阻塞
    updateInteractiveState();
    updateResolutionLabel();
}

void FFCapWindow::on_meetingRadioButton_toggled(bool checked)
{
    if(!checked){
        updateInteractiveState();
        updateResolutionLabel();
        return;
    }
    if(!canLiveStream){
        const QSignalBlocker blocker(ui->meetingRadioButton);
        ui->meetingRadioButton->setChecked(false);
        ui->captureRadioButton->setChecked(true);
        FFThemeDialog::showInfo(this, QStringLiteral("远程会议不可用"),
                                 QStringLiteral("当前版本使用的 FFmpeg 未包含可用的网络推流协议，暂不支持远程会议，已保持“本地录制”模式。"));
        updateInteractiveState();
        updateResolutionLabel();
        return;
    }
    updateInteractiveState();
    updateResolutionLabel();
    // 「远程会议」不是主界面的内嵌录制模式，而是打开独立的会议模块窗口。
    // 首次创建模块需要加载多媒体和会议界面组件，可能耗时数秒，先显示等待遮罩再开始创建。
    showMeetingLaunchOverlay();
    QTimer::singleShot(90, this, [this](){
        if(captureState != CaptureState::Idle){
            hideMeetingLaunchOverlay();
            return;
        }
        if(ui->meetingRadioButton->isChecked()){
            QSignalBlocker blocker(ui->meetingRadioButton);
            ui->meetingRadioButton->setChecked(false);
        }
        if(!ui->captureRadioButton->isChecked()){
            ui->captureRadioButton->setChecked(true);
        }
        openMeetingModule();
    });
}

void FFCapWindow::on_beautyCheckBox_toggled(bool checked)
{
    if(!captureCtx){
        return;
    }
    if(checked){
        int smoothValue = ui->smoothSlider->value();
        int whiteValue = ui->whiteSlider->value();
        evQueue->enqueue(new FFBeautyEvent(captureCtx, smoothValue, whiteValue));

        // 美颜只作用于摄像头/视频文件；屏幕采集保持原始像素，避免把文字糊掉
        if(!beautyAutoEnabling && !ui->cameraCheckBox->isChecked() && !ui->videoCheckBox->isChecked()){
            FFThemeDialog::showInfo(this, QStringLiteral("美颜作用于摄像头 / 视频文件"),
                                     QStringLiteral("当前只选了屏幕采集，屏幕画面保持原样以确保文字清晰。勾选“摄像头”或“视频文件”后，磨皮和美白会立即生效。"));
        }
    }
    else{
        evQueue->enqueue(new FFBeautyEvent(captureCtx, 0, 0));
    }
}

void FFCapWindow::on_microphoneVlomeSlider_valueChanged(int value)
{
    double volume = value * 1.0 / 100;

    FFEvent* volumeEvent = new FFVolumeEvent(captureCtx,volume,MICROPHONE);
    evQueue->enqueue(volumeEvent);
}

void FFCapWindow::on_smoothSlider_valueChanged(int value)
{
    if(!captureCtx){
        return;
    }
    if(!ui->beautyCheckBox->isChecked()){
        // 拖动磨皮/美白滑块即自动开启美颜，不再出现“调了数值但没开开关所以没效果”
        beautyAutoEnabling = true;
        ui->beautyCheckBox->setChecked(true);
        beautyAutoEnabling = false;
        return;
    }
    evQueue->enqueue(new FFBeautyEvent(captureCtx, value, ui->whiteSlider->value()));
}

void FFCapWindow::on_whiteSlider_valueChanged(int value)
{
    if(!captureCtx){
        return;
    }
    if(!ui->beautyCheckBox->isChecked()){
        beautyAutoEnabling = true;
        ui->beautyCheckBox->setChecked(true);
        beautyAutoEnabling = false;
        return;
    }
    evQueue->enqueue(new FFBeautyEvent(captureCtx, ui->smoothSlider->value(), value));
}

void FFCapWindow::on_audioVolumeSlider_valueChanged(int value)
{
    double volume = value * 1.0 / 100;

    FFEvent* volumeEvent = new FFVolumeEvent(captureCtx,volume,AUDIO);
    evQueue->enqueue(volumeEvent);
}
