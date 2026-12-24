#ifndef FFCAPWINDOW_H
#define FFCAPWINDOW_H

#include <QWidget>
#include <QMouseEvent>
#include <QPainter>
#include<QSet>
#include<QBoxLayout>
#include<QFileDialog>
#include<mutex>
#include<atomic>
#include<QTimer>
#include<QThread>
#include<QPixmap>
#include<QPointer>
#include<QString>
#include<QList>
#include<QPair>
#include "capture/ffcaptureutil.h"

QT_BEGIN_NAMESPACE
namespace Ui { class FFCapWindow; }
QT_END_NAMESPACE

#ifndef RESIZE_DIR
#define RESIZE_DIR
enum ResizeDir {
    NODIR,
    TOP,
    BOTTOM,
    LEFT,
    RIGHT,
    BOTTOM_LEFT,
    BOTTOM_RIGHT,
    TOP_LEFT,
    TOP_RIGHT
};
#endif

const int BORDER_WIDTH = 10;

class AVFrame;
class FFRenderWidget;
class FFVFilter;
class FFVRender;
class FFCaptureContext;
class FFEventQueue;
class QFrame;
class FFCountdownOverlay;
class FFRecordToolbar;
class FFMeetingPanel;
class FFMeetingClient;
class FFMeetingWindow;
class QLabel;

class FFCapWindow : public QWidget
{
    Q_OBJECT

public:
    FFCapWindow(QWidget *parent = nullptr);
    virtual ~FFCapWindow() override;

    bool getMaxSizeFlag();
    void setVFilter(FFVFilter* vFilter);
    void setVRender(FFVRender* vRender_);

    void init(FFCaptureContext* captureCtx_);
    void adjustStatckNumber(int type);
    void toggleMaximize();

    // 线程安全：投递最新预览帧（合并过期帧，避免界面繁忙时事件积压）
    void postScreenFrame(AVFrame* frame);
    void postCameraFrame(AVFrame* frame);
    void postVideoFrame(AVFrame* frame);

    // 独立会议模块使用的接口
    QList<QPair<QString, QString>> cameraDeviceOptions() const;
    QList<QPair<QString, QString>> microphoneDeviceOptions() const;
    bool startMeetingFromModule(const QString& hostName,
                                bool shareScreen, bool shareCamera, const QString& cameraUrl,
                                bool shareMic, const QString& micUrl, bool shareAudio,
                                QString* error);
    void endMeetingFromModule();
    void showMainWindowFromModule();
    QString meetingDisplayKey() const;
    QString meetingRawKey() const;
    QString meetingJoinUrl() const;
    QString meetingShareSummary() const;
    QString meetingHostName() const;
    bool meetingShareScreen() const { return meetingShareScreenActive; }
    bool meetingShareCamera() const { return meetingShareCameraActive; }
    bool meetingShareMic() const { return meetingShareMicActive; }
    bool meetingShareAudio() const { return meetingShareAudioActive; }
    bool setMeetingMicEnabled(bool enabled);
    bool setMeetingCameraEnabled(bool enabled);

signals:
    void devicesUpdated();
    void meetingMediaStateChanged(bool mic, bool camera);

public slots:
    void sendScreenFrame(AVFrame*frame);
    void sendCameraFrame(AVFrame* frame);
    void sendVideoFrame(AVFrame* frame);
    bool peekVideoReady();
    void getOverlayPos(int *x,int *y,int *w,int *h,int type);
    const std::vector<int>& getOverlayNumbers();
    void setCaptureProcessTime(int64_t seconds);
    void onSourceOpenFailed(int type);
    void onStartFailed(const QString& reason);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event)override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
private slots:
    void on_closeBtn_clicked();
    void on_maximizeBtn_clicked();
    void on_minimizeBtn_clicked();

    void on_startBtn_clicked();
    void on_cameraCheckBox_toggled(bool checked);

    void on_cameraComboBox_currentIndexChanged(int index);

    void on_screenCheckBox_toggled(bool checked);

    void on_videoCheckBox_toggled(bool checked);
    void on_microphoneCheckBox_toggled(bool checked);

    void on_audioCheckBox_toggled(bool checked);

    void on_stopBtn_clicked();

    void on_beautyCheckBox_toggled(bool checked);

    void on_microphoneVlomeSlider_valueChanged(int value);

    void on_smoothSlider_valueChanged(int value);

    void on_whiteSlider_valueChanged(int value);

    void on_audioVolumeSlider_valueChanged(int value);

    void on_browseBtn_clicked();

    void on_refreshDevicesBtn_clicked();

    void on_captureRadioButton_toggled(bool checked);
    void on_liveRadioButton_toggled(bool checked);
    void on_meetingRadioButton_toggled(bool checked);

    void on_microphoneComboBox_currentIndexChanged(int index);

    void applyPendingPreviewFrames();
    void onCountdownTick();

private:
    enum class CaptureState {
        Idle,
        Countdown,
        Recording,
        Paused
    };

    enum ResizeDir getResizeDirction(const QPoint &pos);
    void resizeChildWidget(FFRenderWidget* pChildWidget);
    void calcChildWidget(FFRenderWidget* pChildWidget);
    void setStackOrder(FFRenderWidget* widget1,FFRenderWidget* widget2);
    void getCameraOverlayPos(int *x,int *y,int *w,int *h);
    void getScreenOverlayPos(int *x,int *y,int *w,int *h);
    void getVideoOverlayPos(int *x,int *y,int *w,int *h);
    void changeUIState(QWidget *widget);

    void refreshDeviceList();
    void applyDeviceList(const QList<FFDShowDevice>& cameras, const QList<FFDShowDevice>& microphones);
    void placeNewPreview(FFRenderWidget* widget, bool primary);
    void updateSourceSummary();
    void updateCaptureUI();
    void updateInteractiveState();
    void showStartupError(const QString& message);
    QString defaultCapturePath() const;
    void beginCountdown(const QString& url, const QString& format);
    void cancelCountdown();
    void finishCountdown();
    void togglePause();
    void stopCapture();
    void updateRecordBar();
    void showMainFromBar();
    void updateResolutionLabel();
    void updatePreviewActivity();
    void updatePreviewInteractivity();
    AVFrame* takePendingFrame(AVFrame*& slot);
    void openCameraSource();
    void closeCameraSource();
    QString currentCameraUrl() const;
    QString currentMicrophoneUrl() const;
    static void repolish(QWidget* widget);
    // 直播密钥：每次开始推流自动生成，观众在观看页输入密钥后才能观看
    QString generateLiveKey() const;
    static QString formatLiveKey(const QString& rawKey);
    bool showLiveKeyDialog(const QString& rawKey, const QString& viewerUrl, const QString& directUrl);
    bool showMeetingKeyDialog(const QString& rawKey, const QString& joinUrl, const QString& directUrl);
    void updateLiveKeyLabel();
    void startMeetingSession();
    void stopMeetingSession();
    void refreshMeetingShareSummary();
    void openMeetingModule();
    void showMeetingLaunchOverlay();
    void hideMeetingLaunchOverlay();
private:
    Ui::FFCapWindow *ui;
    QPoint dragPos;
    QRect initialGeometry;
    enum ResizeDir resizeDir = NODIR;
    FFRenderWidget* cameraWidget = nullptr;
    FFRenderWidget* screenWidget = nullptr;
    FFRenderWidget* videoWidget = nullptr;
    FFVRender* vRender = nullptr;

    bool maxSizeFlag = false;
    bool beautyAutoEnabling = false;
    bool systemOperating = false;
    bool canLiveStream = false;

    FFVFilter* vFilter = nullptr;

    QSet<FFRenderWidget*>renderWidgetSet;
    FFCaptureContext* captureCtx = nullptr;
    FFEventQueue* evQueue = nullptr;

    std::mutex mutex;
    std::vector<int>overlayNumbers;

    CaptureState captureState = CaptureState::Idle;
    bool hasCameraDevices = false;
    bool hasMicrophoneDevices = false;
    QString videoFileName;
    bool deviceScanning = false;
    QString pendingCameraUrl;
    QString pendingMicrophoneUrl;
    QPointer<QThread> deviceThread;
    QFrame* previewPlaceholder = nullptr;
    QPixmap paperCache;
    void rebuildPaperCache();

    // 录制前倒计时
    QTimer* countdownTimer = nullptr;
    FFCountdownOverlay* countdownOverlay = nullptr;
    FFRecordToolbar* recordBar = nullptr;
    int countdownRemaining = 0;
    QString pendingUrl;
    QString pendingFormat;

    // 本次直播的随机密钥与观看地址（非直播时为空）
    QLabel* liveKeyLabel = nullptr;
    QString currentLiveKey;
    QString currentLiveViewerUrl;
    QString currentLiveDirectUrl;

    // 远程会议
    FFMeetingPanel* meetingPanel = nullptr;
    FFMeetingClient* meetingClient = nullptr;
    bool pendingMeeting = false;
    bool meetingActive = false;
    FFMeetingWindow* meetingModule = nullptr;
    QWidget* meetingLaunchOverlay = nullptr;
    bool meetingFromModule = false;
    QString meetingHostNameValue;
    QString meetingShareSummaryValue;
    QString meetingCameraUrlValue;
    QString meetingMicUrlValue;
    bool meetingShareScreenActive = false;
    bool meetingShareCameraActive = false;
    bool meetingShareMicActive = false;
    bool meetingShareAudioActive = false;

    // 预览帧合并投递
    std::mutex previewFrameMutex;
    AVFrame* pendingScreenFrame = nullptr;
    AVFrame* pendingCameraFrame = nullptr;
    AVFrame* pendingVideoFrame = nullptr;
    std::atomic<bool> previewFramePosted{false};

    // 后台运行时暂停预览渲染/屏幕采集，避免持续抓屏和重绘拖慢其他程序
    bool previewUploadPaused = false;
    bool screenSourceSuspended = false;
};
#endif // FFCAPWINDOW_H
