#ifndef FFMEETINGCLIENT_H
#define FFMEETINGCLIENT_H

#include <QObject>
#include <QUrl>
#include <QString>
#include <QByteArray>
#include <QJsonArray>

class QWebSocket;
class QTimer;

// 远程会议 WebSocket 客户端（主持人端）：
// 连接服务器中转，接收远端参与者的语音（G.711 μ-law 16kHz）、摄像头 JPEG 画面、文字消息和成员列表。
class FFMeetingClient : public QObject
{
    Q_OBJECT
public:
    explicit FFMeetingClient(QObject *parent = nullptr);
    ~FFMeetingClient() override;

    void connectToRoom(const QUrl& wsUrl, const QString& room, const QString& name);
    void disconnectFromRoom();
    bool isConnected() const;
    void sendChat(const QString& text);

signals:
    void connected();
    void disconnected();
    void errorOccurred(const QString& message);
    void rosterReceived(const QJsonArray& participants);
    void chatReceived(const QString& from, const QString& text);
    void audioReceived(const QByteArray& mulaw);
    void audioReceivedFrom(int id, const QByteArray& mulaw);
    void videoReceived(int id, const QByteArray& jpeg);
    void mediaStateReceived(int id, bool audio, bool video);
    void hostLeft();

private slots:
    void onSocketConnected();
    void onSocketDisconnected();
    void onTextMessage(const QString& message);
    void onBinaryMessage(const QByteArray& data);
    void onSocketError(int error);

private:
    QWebSocket* socket = nullptr;
    QTimer* pingTimer = nullptr;
    QUrl url;
    QString room;
    QString name;
    bool joined = false;
};

#endif // FFMEETINGCLIENT_H
