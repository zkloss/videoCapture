#include "ffmeetingpanel.h"

#include <QApplication>
#include <QClipboard>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QScrollBar>
#include <QTextBrowser>
#include <QTimer>
#include <QVBoxLayout>
#include <QMediaDevices>
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QIODevice>

namespace {
const char* kGhostBtnStyle =
        "QPushButton{background:#FFFDF8;color:#2B2118;border:2px solid #2B2118;border-radius:9px;"
        "padding:5px 10px;font-size:9.5pt;font-weight:700;}"
        "QPushButton:hover{background:#FFE27A;}"
        "QPushButton:pressed{background:#F6D45C;}"
        "QPushButton:disabled{color:#A99D8D;border-color:#C9BFAF;background:#F6F1E7;}";

const char* kOrangeBtnStyle =
        "QPushButton{background:#EB6834;color:#FFFFFF;border:2px solid #2B2118;border-radius:9px;"
        "padding:5px 12px;font-size:9.5pt;font-weight:700;}"
        "QPushButton:hover{background:#F07A47;}"
        "QPushButton:pressed{background:#D55726;}"
        "QPushButton:disabled{background:#D9C9B6;color:#FFFDF8;border-color:#B7A894;}";

inline qint16 decodeMuLaw(quint8 u)
{
    u = static_cast<quint8>(~u);
    int t = ((u & 0x0F) << 3) + 0x84;
    t <<= ((u & 0x70) >> 4);
    return static_cast<qint16>((u & 0x80) ? (0x84 - t) : (t - 0x84));
}
}

FFMeetingPanel::FFMeetingPanel(QWidget *parent)
    : QWidget(parent)
{
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_QuitOnClose, false);
    setWindowTitle(QStringLiteral("远程会议"));
    setFixedSize(600, 742);
    setMouseTracking(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 16, 20, 16);
    root->setSpacing(8);

    // ---------- 标题栏 ----------
    auto* titleRow = new QHBoxLayout();
    titleRow->setSpacing(8);
    auto* title = new QLabel(QStringLiteral("远程会议"), this);
    title->setStyleSheet(QStringLiteral("color:#2B2118;font-size:14pt;font-weight:800;background:transparent;"));
    keyLabel = new QLabel(QStringLiteral("密钥 --------"), this);
    keyLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    keyLabel->setStyleSheet(QStringLiteral(
            "QLabel{background:#FFE27A;color:#2B2118;border:2px solid #2B2118;border-radius:8px;"
            "padding:3px 9px;font-size:9.5pt;font-weight:800;letter-spacing:1px;}"));
    copyBtn = new QPushButton(QStringLiteral("复制加入信息"), this);
    copyBtn->setCursor(Qt::PointingHandCursor);
    copyBtn->setStyleSheet(QString::fromLatin1(kGhostBtnStyle));
    copyBtn->setFixedHeight(30);
    auto* hideBtn = new QPushButton(QStringLiteral("—"), this);
    hideBtn->setToolTip(QStringLiteral("收起会议面板，会议继续；可通过悬浮控制条结束会议"));
    hideBtn->setCursor(Qt::PointingHandCursor);
    hideBtn->setStyleSheet(QString::fromLatin1(kGhostBtnStyle));
    hideBtn->setFixedSize(32, 30);
    titleRow->addWidget(title);
    titleRow->addWidget(keyLabel);
    titleRow->addStretch(1);
    titleRow->addWidget(copyBtn);
    titleRow->addWidget(hideBtn);
    root->addLayout(titleRow);

    infoLabel = new QLabel(QStringLiteral("等待发起会议…"), this);
    infoLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    infoLabel->setStyleSheet(QStringLiteral("color:#7D7265;font-size:9pt;background:transparent;"));
    infoLabel->setWordWrap(false);
    root->addWidget(infoLabel);

    // ---------- 对方摄像头画面 ----------
    tilesHost = new QWidget(this);
    tilesHost->setFixedHeight(338);
    tilesHost->setStyleSheet(QStringLiteral("background:transparent;"));
    tilesLayout = new QGridLayout(tilesHost);
    tilesLayout->setContentsMargins(0, 0, 0, 0);
    tilesLayout->setHorizontalSpacing(8);
    tilesLayout->setVerticalSpacing(8);
    tilesLayout->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    tilesPlaceholder = new QLabel(QStringLiteral("等待对方加入会议…"), tilesHost);
    tilesPlaceholder->setAlignment(Qt::AlignCenter);
    tilesPlaceholder->setStyleSheet(QStringLiteral(
            "QLabel{color:#7D7265;font-size:10pt;font-weight:600;background:#F6F1E7;"
            "border:2px dashed #C8B9A5;border-radius:12px;}"));
    tilesPlaceholder->setFixedSize(552, 164);
    tilesLayout->addWidget(tilesPlaceholder, 0, 0, 2, 2, Qt::AlignLeft | Qt::AlignTop);
    root->addWidget(tilesHost);

    // ---------- 文字聊天 ----------
    auto* chatTitle = new QLabel(QStringLiteral("文字聊天"), this);
    chatTitle->setStyleSheet(QStringLiteral("color:#2B2118;font-size:10pt;font-weight:800;background:transparent;"));
    root->addWidget(chatTitle);

    chatLog = new QTextBrowser(this);
    chatLog->setOpenExternalLinks(false);
    chatLog->setFixedHeight(126);
    chatLog->setStyleSheet(QStringLiteral(
            "QTextBrowser{background:#F6F1E7;color:#2B2118;border:2px solid #2B2118;border-radius:10px;"
            "padding:6px 8px;font-size:9.5pt;}"));
    root->addWidget(chatLog);

    auto* inputRow = new QHBoxLayout();
    inputRow->setSpacing(8);
    chatInput = new QLineEdit(this);
    chatInput->setPlaceholderText(QStringLiteral("输入消息，回车发送…"));
    chatInput->setMaxLength(500);
    chatInput->setFixedHeight(36);
    chatInput->setStyleSheet(QStringLiteral(
            "QLineEdit{background:#FFFDF8;color:#2B2118;border:2px solid #2B2118;border-radius:9px;"
            "padding:4px 10px;font-size:9.5pt;}"
            "QLineEdit:focus{border-color:#EB6834;}"));
    sendBtn = new QPushButton(QStringLiteral("发送"), this);
    sendBtn->setCursor(Qt::PointingHandCursor);
    sendBtn->setStyleSheet(QString::fromLatin1(kOrangeBtnStyle));
    sendBtn->setFixedSize(78, 36);
    sendBtn->setEnabled(false);
    inputRow->addWidget(chatInput, 1);
    inputRow->addWidget(sendBtn);
    root->addLayout(inputRow);

    // ---------- 底部状态与操作 ----------
    auto* footerRow = new QHBoxLayout();
    footerRow->setSpacing(8);
    statusLabel = new QLabel(QStringLiteral("正在连接会议服务器…"), this);
    statusLabel->setStyleSheet(QStringLiteral("color:#7D7265;font-size:9pt;background:transparent;"));
    statusLabel->setMinimumWidth(0);
    muted = false;
    muteBtn = new QPushButton(QStringLiteral("对方语音：开"), this);
    muteBtn->setCheckable(true);
    muteBtn->setCursor(Qt::PointingHandCursor);
    muteBtn->setStyleSheet(QString::fromLatin1(kGhostBtnStyle));
    muteBtn->setFixedHeight(34);
    auto* endBtn = new QPushButton(QStringLiteral("结束会议"), this);
    endBtn->setCursor(Qt::PointingHandCursor);
    endBtn->setStyleSheet(QString::fromLatin1(kOrangeBtnStyle));
    endBtn->setFixedHeight(34);
    footerRow->addWidget(statusLabel, 1);
    footerRow->addWidget(muteBtn);
    footerRow->addWidget(endBtn);
    root->addLayout(footerRow);

    connect(copyBtn, &QPushButton::clicked, this, [this](){
        const QString text = QStringLiteral("远程会议\n会议密钥：%1\n加入链接：%2\n\n对方打开链接，输入会议密钥并点击“加入会议”，即可观看屏幕并语音/视频/文字沟通。")
                .arg(displayKey, joinUrl);
        QApplication::clipboard()->setText(text);
        copyBtn->setText(QStringLiteral("已复制"));
        QTimer::singleShot(1500, this, [this](){
            if(copyBtn){ copyBtn->setText(QStringLiteral("复制加入信息")); }
        });
    });
    connect(hideBtn, &QPushButton::clicked, this, &QWidget::hide);
    connect(sendBtn, &QPushButton::clicked, this, &FFMeetingPanel::sendChatFromInput);
    connect(chatInput, &QLineEdit::returnPressed, this, &FFMeetingPanel::sendChatFromInput);
    connect(muteBtn, &QPushButton::toggled, this, [this](bool checked){
        muted = checked;
        muteBtn->setText(checked ? QStringLiteral("对方语音：静音中") : QStringLiteral("对方语音：开"));
    });
    connect(endBtn, &QPushButton::clicked, this, [this](){
        emit endMeetingRequested();
    });

    initAudio();
    updateTilesAreaHeight();
}

FFMeetingPanel::~FFMeetingPanel()
{
    if(audioSink){
        audioSink->stop();
    }
    qDeleteAll(tiles);
    tiles.clear();
}

void FFMeetingPanel::initAudio()
{
    try{
        const QList<QAudioDevice> devices = QMediaDevices::audioOutputs();
        if(devices.isEmpty()){
            audioReady = false;
            return;
        }
        const QAudioDevice device = QMediaDevices::defaultAudioOutput();
        QAudioFormat format;
        format.setSampleRate(48000);
        format.setChannelCount(1);
        format.setSampleFormat(QAudioFormat::Int16);
        if(!device.isFormatSupported(format)){
            format.setChannelCount(2);
        }
        if(!device.isFormatSupported(format)){
            audioReady = false;
            return;
        }
        audioChannels = format.channelCount();
        audioSink = new QAudioSink(device, format, this);
        audioSink->setBufferSize(48000 * 2 * audioChannels / 5); // 约 200 ms 缓冲
        audioDevice = audioSink->start();
        audioReady = (audioDevice != nullptr && audioSink->error() == QAudio::NoError);
    }
    catch(...){
        audioReady = false;
    }
}

void FFMeetingPanel::setRoomInfo(const QString& key, const QString& url)
{
    displayKey = key;
    joinUrl = url;
    if(keyLabel){
        keyLabel->setText(QStringLiteral("密钥 %1").arg(key));
    }
    if(infoLabel){
        infoLabel->setText(QStringLiteral("加入链接：%1").arg(url));
        infoLabel->setToolTip(QStringLiteral("对方打开此链接，输入密钥加入会议"));
    }
}

void FFMeetingPanel::setConnectionState(bool isConnected, const QString& message)
{
    connected = isConnected;
    if(sendBtn){
        sendBtn->setEnabled(connected);
    }
    if(statusLabel){
        statusLabel->setText(message);
    }
}

void FFMeetingPanel::sendChatFromInput()
{
    if(!connected || chatInput == nullptr){
        return;
    }
    const QString text = chatInput->text().trimmed();
    if(text.isEmpty()){
        return;
    }
    emit chatSendRequested(text);
    chatInput->clear();
}

void FFMeetingPanel::appendSystem(const QString& text)
{
    appendChat(QString(), text);
}

void FFMeetingPanel::appendChat(const QString& from, const QString& text)
{
    if(chatLog == nullptr){
        return;
    }
    if(from.isEmpty()){
        chatLog->insertHtml(QStringLiteral("<div style='margin:3px 0;color:#7d7265;font-size:9pt;'>%1</div>")
                            .arg(text.toHtmlEscaped()));
    }
    else{
        chatLog->insertHtml(QStringLiteral(
                "<div style='margin:3px 0;'><span style='color:#c8431a;font-weight:700;'>%1：</span>"
                "<span style='color:#2b2118;'>%2</span></div>")
                            .arg(from.toHtmlEscaped(), text.toHtmlEscaped()));
    }
    if(QScrollBar* bar = chatLog->verticalScrollBar()){
        bar->setValue(bar->maximum());
    }
}

void FFMeetingPanel::updateTilesAreaHeight()
{
    if(tilesHost == nullptr){
        return;
    }
    const int rows = tiles.isEmpty() ? 1 : ((tiles.size() + 1) / 2);
    const bool compact = (rows <= 1);
    const int hostHeight = compact ? 170 : 338;
    const int panelHeight = compact ? 574 : 742;
    if(tilesHost->height() != hostHeight){
        tilesHost->setFixedHeight(hostHeight);
    }
    if(height() != panelHeight){
        setFixedHeight(panelHeight);
    }
}

void FFMeetingPanel::updateTilesPlaceholder()
{
    if(tilesPlaceholder == nullptr){
        return;
    }
    int guestCount = 0;
    for(auto it = names.constBegin(); it != names.constEnd(); ++it){
        if(it.key() > 0){
            ++guestCount;
        }
    }
    if(!tiles.isEmpty()){
        tilesPlaceholder->hide();
        return;
    }
    tilesPlaceholder->setText(guestCount > 0
                              ? QStringLiteral("对方已加入会议 · 摄像头未开启")
                              : QStringLiteral("等待对方加入会议…"));
    tilesPlaceholder->show();
}

FFMeetingPanel::Tile* FFMeetingPanel::ensureTile(int id)
{
    if(tiles.contains(id)){
        return tiles.value(id);
    }
    if(tiles.size() >= 4){
        return nullptr;
    }
    auto* frame = new QFrame(tilesHost);
    frame->setStyleSheet(QStringLiteral("QFrame{background:transparent;border:none;}"));
    frame->setFixedSize(264, 164);
    auto* layout = new QVBoxLayout(frame);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    auto* image = new QLabel(frame);
    image->setFixedSize(264, 144);
    image->setAlignment(Qt::AlignCenter);
    image->setStyleSheet(QStringLiteral(
            "QLabel{background:#1E1A16;color:#F6F1E7;border:2px solid #2B2118;border-radius:10px;"
            "font-size:9pt;}"));
    image->setText(QStringLiteral("等待画面…"));
    auto* name = new QLabel(names.value(id, QStringLiteral("访客")), frame);
    name->setAlignment(Qt::AlignCenter);
    name->setStyleSheet(QStringLiteral("color:#2B2118;font-size:9pt;font-weight:700;background:transparent;"));
    layout->addWidget(image);
    layout->addWidget(name);

    auto* tile = new Tile();
    tile->frame = frame;
    tile->image = image;
    tile->name = name;
    tiles.insert(id, tile);

    // 重新排成 2 列网格
    int index = 0;
    for(Tile* t : tiles){
        tilesLayout->addWidget(t->frame, index / 2, index % 2, Qt::AlignLeft | Qt::AlignTop);
        ++index;
    }
    updateTilesPlaceholder();
    updateTilesAreaHeight();
    return tile;
}

void FFMeetingPanel::refreshTileNames()
{
    for(auto it = tiles.constBegin(); it != tiles.constEnd(); ++it){
        if(it.value() && it.value()->name){
            it.value()->name->setText(names.value(it.key(), QStringLiteral("访客")));
        }
    }
}

void FFMeetingPanel::setRoster(const QJsonArray& participants)
{
    QHash<int, QString> newNames;
    QSet<int> guestIds;
    for(const QJsonValue& value : participants){
        if(!value.isObject()){
            continue;
        }
        const QJsonObject obj = value.toObject();
        const int id = obj.value(QStringLiteral("id")).toInt(-1);
        if(id < 0){
            continue;
        }
        const QString name = obj.value(QStringLiteral("name")).toString();
        newNames.insert(id, name.isEmpty() ? QStringLiteral("访客") : name);
        if(id > 0){
            guestIds.insert(id);
        }
    }
    names = newNames;

    // 在聊天区提示谁加入了 / 离开了会议，像会议软件一样有成员进出记录
    if(!rosterInitialized){
        rosterInitialized = true;
    }
    else{
        for(auto it = newNames.constBegin(); it != newNames.constEnd(); ++it){
            const int id = it.key();
            if(id <= 0 || previousNames.contains(id)){
                continue;
            }
            appendSystem(QStringLiteral("%1 加入了会议").arg(it.value()));
        }
        for(auto it = previousNames.constBegin(); it != previousNames.constEnd(); ++it){
            const int id = it.key();
            if(id <= 0 || newNames.contains(id)){
                continue;
            }
            appendSystem(QStringLiteral("%1 离开了会议").arg(it.value()));
        }
    }
    previousNames = newNames;

    // 移除已经离开的参与者画面
    QList<int> stale;
    for(auto it = tiles.constBegin(); it != tiles.constEnd(); ++it){
        if(!guestIds.contains(it.key())){
            stale.append(it.key());
        }
    }
    for(int id : stale){
        Tile* tile = tiles.take(id);
        if(tile){
            tilesLayout->removeWidget(tile->frame);
            tile->frame->deleteLater();
            delete tile;
        }
    }
    // 重新排布剩余画面
    int index = 0;
    for(Tile* t : tiles){
        tilesLayout->addWidget(t->frame, index / 2, index % 2, Qt::AlignLeft | Qt::AlignTop);
        ++index;
    }
    refreshTileNames();
    updateTilesPlaceholder();
    updateTilesAreaHeight();

    if(statusLabel){
        QStringList guestNames;
        for(int id : guestIds){
            guestNames.append(newNames.value(id));
        }
        if(connected){
            if(guestNames.isEmpty()){
                statusLabel->setText(QStringLiteral("会议进行中 · 等待对方加入…"));
            }
            else{
                statusLabel->setText(QStringLiteral("会议进行中 · 成员 %1 人 · 对方：%2")
                                     .arg(guestIds.size() + 1)
                                     .arg(guestNames.join(QStringLiteral("、"))));
            }
        }
    }
}

void FFMeetingPanel::showGuestVideo(int id, const QByteArray& jpeg)
{
    if(jpeg.isEmpty()){
        return;
    }
    QImage image;
    if(!image.loadFromData(jpeg, "JPEG") || image.isNull()){
        return;
    }
    Tile* tile = ensureTile(id);
    if(tile == nullptr){
        return;
    }
    const QPixmap pixmap = QPixmap::fromImage(image).scaled(
                tile->image->size() - QSize(4, 4), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    tile->image->setText(QString());
    tile->image->setPixmap(pixmap);
}

void FFMeetingPanel::playGuestAudio(const QByteArray& mulaw)
{
    if(muted || !audioReady || audioDevice == nullptr || mulaw.isEmpty()){
        return;
    }
    // G.711 μ-law 16 kHz -> PCM16 48 kHz（3 倍线性插值），单/双声道输出
    const int n = mulaw.size();
    QByteArray out;
    out.resize(n * 3 * audioChannels * 2);
    qint16* dst = reinterpret_cast<qint16*>(out.data());
    int pos = 0;
    for(int i = 0; i < n; ++i){
        const qint16 target = decodeMuLaw(static_cast<quint8>(mulaw.at(i)));
        const qint16 start = lastAudioSample;
        for(int k = 0; k < 3; ++k){
            const qint16 v = static_cast<qint16>(start + (target - start) * k / 3);
            if(audioChannels == 1){
                dst[pos++] = v;
            }
            else{
                dst[pos++] = v;
                dst[pos++] = v;
            }
        }
        lastAudioSample = target;
    }
    if(audioSink && audioDevice->bytesToWrite() > audioSink->bufferSize()){
        return; // 网络抖动导致缓冲堆积时丢弃旧块，避免延迟越积越大
    }
    audioDevice->write(out);
}

void FFMeetingPanel::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath path;
    path.addRoundedRect(QRectF(1, 1, width() - 2, height() - 2), 18, 18);
    painter.fillPath(path, QColor(QStringLiteral("#FFFDF8")));
    painter.setPen(QPen(QColor(QStringLiteral("#2B2118")), 2));
    painter.drawPath(path);
}

void FFMeetingPanel::mousePressEvent(QMouseEvent *event)
{
    if(event->button() == Qt::LeftButton && event->position().y() < 56){
        dragging = true;
        dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void FFMeetingPanel::mouseMoveEvent(QMouseEvent *event)
{
    if(dragging){
        move(event->globalPosition().toPoint() - dragOffset);
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void FFMeetingPanel::mouseReleaseEvent(QMouseEvent *event)
{
    dragging = false;
    QWidget::mouseReleaseEvent(event);
}
