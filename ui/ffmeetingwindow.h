#ifndef FFMEETINGWINDOW_H
#define FFMEETINGWINDOW_H

#include <QWidget>
#include <QHash>
#include <QSet>
#include <QJsonArray>
#include <QByteArray>
#include <QString>

class QLabel;
class QFrame;
class QTextBrowser;
class QLineEdit;
class QPushButton;
class QComboBox;
class QScrollArea;
class QStackedWidget;
class QTimer;
class QVBoxLayout;
class QHBoxLayout;
class QAudioSink;
class QIODevice;
class FFWarmCheckBox;
class FFCapWindow;
class FFMeetingClient;

// 独立的远程会议模块：
// 准备页选择共享内容（屏幕/摄像头/麦克风/桌面音频）和名字，创建会议后进入会议室页面，
// 显示会议密钥、成员列表、聊天、参会者摄像头画面，并播放参会者语音。
class FFMeetingWindow : public QWidget
{
    Q_OBJECT
public:
    explicit FFMeetingWindow(FFCapWindow* capWindow, QWidget* parent = nullptr);
    ~FFMeetingWindow() override;

    void prepareSetup(const QString& notice = QString());
    bool isInMeeting() const { return inMeeting; }
    void handleMeetingStartFailed(const QString& reason);

signals:
    void closedByUser();

protected:
    void paintEvent(QPaintEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    struct Tile {
        QFrame* frame = nullptr;
        QLabel* image = nullptr;
        QLabel* name = nullptr;
    };

    QWidget* buildSetupPage();
    QWidget* buildRoomPage();
    QFrame* createTile(const QString& title, const QString& initial, QLabel** imageOut, QLabel** nameOut, bool host);
    QString shortShareSummary() const;
    void updateTilesContainerSize();

    void loadDeviceOptions();
    QString sourceSummaryText() const;
    void updateSetupSummary();
    void onStartClicked();
    void enterRoom();
    void resetRoomUi();
    void onEndMeetingClicked();
    void onCopyInvite();

    void connectClient();
    void disconnectClient();
    void applyRoster(const QJsonArray& participants);
    void renderMembers();
    void appendChat(const QString& from, const QString& text);
    void appendSystem(const QString& text);
    Tile* ensureTile(int id);
    void showGuestVideo(int id, const QByteArray& jpeg);
    void updateTilesPlaceholder();
    void updateRoomHeader();
    void updateHostAvUi();
    void updateClock();
    void setConnectionMessage(const QString& text, bool ok);
    void initAudio();
    void playGuestAudio(const QByteArray& mulaw);

private:
    FFCapWindow* capWindow = nullptr;
    FFMeetingClient* client = nullptr;
    QStackedWidget* stack = nullptr;
    QWidget* setupPage = nullptr;
    QWidget* roomPage = nullptr;

    // 准备页
    FFWarmCheckBox* screenBox = nullptr;
    FFWarmCheckBox* cameraBox = nullptr;
    FFWarmCheckBox* micBox = nullptr;
    FFWarmCheckBox* audioBox = nullptr;
    QComboBox* cameraCombo = nullptr;
    QComboBox* micCombo = nullptr;
    QLineEdit* nameEdit = nullptr;
    QLabel* setupSummary = nullptr;
    QLabel* setupNotice = nullptr;
    QLabel* setupError = nullptr;
    QPushButton* startBtn = nullptr;
    QPushButton* backBtn = nullptr;

    // 会议室页
    QLabel* keyChip = nullptr;
    QLabel* metaLabel = nullptr;
    QLabel* clockLabel = nullptr;
    QLabel* connectionLabel = nullptr;
    QLabel* qualityLabel = nullptr;
    QLabel* stageIcon = nullptr;
    QLabel* stageTitle = nullptr;
    QLabel* stageCaption = nullptr;
    QLabel* stageSources = nullptr;
    QFrame* hostTileFrame = nullptr;
    QLabel* hostTileImage = nullptr;
    QLabel* hostTileName = nullptr;
    QScrollArea* tilesScroll = nullptr;
    QWidget* tilesContainer = nullptr;
    QHBoxLayout* tilesLayout = nullptr;
    QLabel* tilesHint = nullptr;
    QLabel* memberCountLabel = nullptr;
    QWidget* memberListHost = nullptr;
    QVBoxLayout* memberListLayout = nullptr;
    QTextBrowser* chatLog = nullptr;
    QLineEdit* chatInput = nullptr;
    QPushButton* sendBtn = nullptr;
    QPushButton* copyBtn = nullptr;
    QPushButton* keyCopyBtn = nullptr;
    QPushButton* micToggleBtn = nullptr;
    QPushButton* camToggleBtn = nullptr;
    QLabel* avStatusLabel = nullptr;
    QPushButton* endBtn = nullptr;

    QHash<int, Tile*> tiles;
    QHash<int, QString> names;
    QHash<int, QString> previousNames;
    QHash<int, bool> audioState;
    QHash<int, bool> videoState;
    QSet<int> guestIds;
    bool rosterInitialized = false;

    bool inMeeting = false;
    bool shareScreen = false;
    bool shareCamera = false;
    bool shareMic = false;
    bool shareAudio = false;
    QString hostName;
    QString displayKey;
    QString joinUrl;
    QString roomKey;
    QString sharedSummary;
    qint64 meetingStartMs = 0;
    QTimer* clockTimer = nullptr;

    QAudioSink* audioSink = nullptr;
    QIODevice* audioDevice = nullptr;
    int audioChannels = 1;
    qint16 lastAudioSample = 0;
    bool audioReady = false;
    bool audioInitTried = false;
    bool audioMuted = false;
};

#endif // FFMEETINGWINDOW_H
