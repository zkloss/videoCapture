#include "ffmeetingclient.h"

#include <QWebSocket>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QAbstractSocket>

FFMeetingClient::FFMeetingClient(QObject *parent)
    : QObject(parent)
{
    socket = new QWebSocket(QStringLiteral("videocapture-meeting"), QWebSocketProtocol::VersionLatest, this);
    pingTimer = new QTimer(this);
    pingTimer->setInterval(20000);
    connect(pingTimer, &QTimer::timeout, this, [this](){
        if(socket && socket->state() == QAbstractSocket::ConnectedState){
            socket->ping();
        }
    });

    connect(socket, &QWebSocket::connected, this, &FFMeetingClient::onSocketConnected);
    connect(socket, &QWebSocket::disconnected, this, &FFMeetingClient::onSocketDisconnected);
    connect(socket, &QWebSocket::textMessageReceived, this, &FFMeetingClient::onTextMessage);
    connect(socket, &QWebSocket::binaryMessageReceived, this, &FFMeetingClient::onBinaryMessage);
    connect(socket, &QWebSocket::errorOccurred, this, [this](QAbstractSocket::SocketError error){
        onSocketError(static_cast<int>(error));
    });
}

FFMeetingClient::~FFMeetingClient()
{
    disconnectFromRoom();
}

bool FFMeetingClient::isConnected() const
{
    return socket && socket->state() == QAbstractSocket::ConnectedState && joined;
}

void FFMeetingClient::connectToRoom(const QUrl& wsUrl, const QString& room_, const QString& name_)
{
    disconnectFromRoom();
    url = wsUrl;
    room = room_;
    name = name_.trimmed().isEmpty() ? QStringLiteral("主持人") : name_.trimmed();
    joined = false;
    if(!url.isValid() || url.isEmpty()){
        emit errorOccurred(QStringLiteral("会议服务器地址无效"));
        return;
    }
    socket->open(url);
}

void FFMeetingClient::disconnectFromRoom()
{
    pingTimer->stop();
    joined = false;
    if(socket){
        if(socket->state() != QAbstractSocket::UnconnectedState){
            socket->close();
        }
    }
}

void FFMeetingClient::sendChat(const QString& text)
{
    const QString trimmed = text.trimmed();
    if(trimmed.isEmpty() || !socket || socket->state() != QAbstractSocket::ConnectedState || !joined){
        return;
    }
    QJsonObject obj;
    obj.insert(QStringLiteral("type"), QStringLiteral("chat"));
    obj.insert(QStringLiteral("text"), trimmed.left(500));
    socket->sendTextMessage(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
}

void FFMeetingClient::onSocketConnected()
{
    joined = true;
    QJsonObject obj;
    obj.insert(QStringLiteral("type"), QStringLiteral("join"));
    obj.insert(QStringLiteral("room"), room);
    obj.insert(QStringLiteral("role"), QStringLiteral("host"));
    obj.insert(QStringLiteral("name"), name);
    socket->sendTextMessage(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
    pingTimer->start();
    emit connected();
}

void FFMeetingClient::onSocketDisconnected()
{
    const bool wasJoined = joined;
    joined = false;
    pingTimer->stop();
    if(wasJoined){
        emit disconnected();
    }
}

void FFMeetingClient::onSocketError(int error)
{
    Q_UNUSED(error);
    if(!joined){
        emit errorOccurred(QStringLiteral("无法连接会议服务器，请确认服务器已部署会议服务并检查网络"));
    }
}

void FFMeetingClient::onTextMessage(const QString& message)
{
    const QJsonDocument doc = QJsonDocument::fromJson(message.toUtf8());
    if(!doc.isObject()){
        return;
    }
    const QJsonObject obj = doc.object();
    const QString type = obj.value(QStringLiteral("type")).toString();
    if(type == QStringLiteral("roster")){
        emit rosterReceived(obj.value(QStringLiteral("participants")).toArray());
    }
    else if(type == QStringLiteral("chat")){
        emit chatReceived(obj.value(QStringLiteral("from")).toString(),
                          obj.value(QStringLiteral("text")).toString());
    }
    else if(type == QStringLiteral("media")){
        emit mediaStateReceived(obj.value(QStringLiteral("id")).toInt(),
                                obj.value(QStringLiteral("audio")).toBool(),
                                obj.value(QStringLiteral("video")).toBool());
    }
    else if(type == QStringLiteral("hostLeft")){
        emit hostLeft();
    }
    else if(type == QStringLiteral("error")){
        emit errorOccurred(obj.value(QStringLiteral("message")).toString());
    }
}

void FFMeetingClient::onBinaryMessage(const QByteArray& data)
{
    // [kind:1][id:2 大端][payload...]
    if(data.size() < 3){
        return;
    }
    const quint8 kind = static_cast<quint8>(data.at(0));
    const int id = ((static_cast<quint8>(data.at(1))) << 8) | static_cast<quint8>(data.at(2));
    const QByteArray payload = data.mid(3);
    if(kind == 1){
        emit audioReceived(payload);
        emit audioReceivedFrom(id, payload);
    }
    else if(kind == 2){
        emit videoReceived(id, payload);
    }
}
