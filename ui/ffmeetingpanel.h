#ifndef FFMEETINGPANEL_H
#define FFMEETINGPANEL_H

#include <QWidget>
#include <QHash>
#include <QSet>
#include <QJsonArray>
#include <QByteArray>
#include <QString>
#include <QPoint>

class QLabel;
class QFrame;
class QTextBrowser;
class QLineEdit;
class QPushButton;
class QGridLayout;
class QAudioSink;
class QIODevice;

// 远程会议面板（主持人端）：显示房间信息、对方摄像头画面、文字聊天、对方语音播放与结束会议按钮。
class FFMeetingPanel : public QWidget
{
    Q_OBJECT
public:
    explicit FFMeetingPanel(QWidget *parent = nullptr);
    ~FFMeetingPanel() override;

    void setRoomInfo(const QString& displayKey, const QString& joinUrl);
    void setConnectionState(bool connected, const QString& message);
    void setRoster(const QJsonArray& participants);
    void appendChat(const QString& from, const QString& text);
    void appendSystem(const QString& text);
    void showGuestVideo(int id, const QByteArray& jpeg);
    void playGuestAudio(const QByteArray& mulaw);

signals:
    void endMeetingRequested();
    void chatSendRequested(const QString& text);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    struct Tile {
        QFrame* frame = nullptr;
        QLabel* image = nullptr;
        QLabel* name = nullptr;
    };

    void initAudio();
    void sendChatFromInput();
    void updateTilesPlaceholder();
    void updateTilesAreaHeight();
    void refreshTileNames();
    Tile* ensureTile(int id);

    QLabel* keyLabel = nullptr;
    QLabel* infoLabel = nullptr;
    QLabel* statusLabel = nullptr;
    QLabel* tilesPlaceholder = nullptr;
    QWidget* tilesHost = nullptr;
    QGridLayout* tilesLayout = nullptr;
    QTextBrowser* chatLog = nullptr;
    QLineEdit* chatInput = nullptr;
    QPushButton* sendBtn = nullptr;
    QPushButton* muteBtn = nullptr;
    QPushButton* copyBtn = nullptr;

    QHash<int, Tile*> tiles;
    QHash<int, QString> names;
    QHash<int, QString> previousNames;
    bool rosterInitialized = false;
    QString displayKey;
    QString joinUrl;
    bool connected = false;
    bool muted = false;

    QAudioSink* audioSink = nullptr;
    QIODevice* audioDevice = nullptr;
    int audioChannels = 1;
    qint16 lastAudioSample = 0;
    bool audioReady = false;

    bool dragging = false;
    QPoint dragOffset;
};

#endif // FFMEETINGPANEL_H
