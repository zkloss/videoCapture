#include "ffmeetingwindow.h"
#include "ffcapwindow.h"
#include "ffwarmcheckbox.h"
#include "meeting/ffmeetingclient.h"

#include <QApplication>
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QEventLoop>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QIODevice>
#include <QJsonObject>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QMediaDevices>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QStackedWidget>
#include <QStringList>
#include <QTextBrowser>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

namespace {
const char* kGhostBtnStyle =
        "QPushButton{background:#FFFDF8;color:#2B2118;border:2px solid #2B2118;border-radius:10px;"
        "padding:5px 12px;font-size:9.5pt;font-weight:700;}"
        "QPushButton:hover{background:#FFE27A;}"
        "QPushButton:pressed{background:#F6D45C;}";

const char* kOrangeBtnStyle =
        "QPushButton{background:#EB6834;color:#FFFFFF;border:2px solid #2B2118;border-radius:12px;"
        "padding:6px 14px;font-size:10.5pt;font-weight:800;}"
        "QPushButton:hover{background:#F27C4B;}"
        "QPushButton:pressed{background:#D3531F;}"
        "QPushButton:disabled{background:#D9C9B6;color:#FFFDF8;border-color:#B7A894;}";

const char* kDangerBtnStyle =
        "QPushButton{background:#D93F32;color:#FFFFFF;border:2px solid #2B2118;border-radius:10px;"
        "padding:5px 12px;font-size:9.5pt;font-weight:700;}"
        "QPushButton:hover{background:#E64A3D;}"
        "QPushButton:pressed{background:#B93327;}";

const char* kAvToggleStyle =
        "QPushButton{background:#F6F1E7;color:#2B2118;border:2px solid #2B2118;border-radius:16px;"
        "padding:7px 18px;font-size:10pt;font-weight:800;}"
        "QPushButton:hover{background:#FFE27A;}"
        "QPushButton:checked{background:#EB6834;color:#FFFFFF;}"
        "QPushButton:checked:hover{background:#F27C4B;}"
        "QPushButton:pressed{background:#F6D45C;color:#2B2118;}";

void addHardShadow(QWidget* widget, int offset = 6)
{
    if(widget == nullptr){
        return;
    }
    auto* effect = new QGraphicsDropShadowEffect(widget);
    effect->setBlurRadius(0);
    effect->setOffset(offset, offset);
    effect->setColor(QColor(43, 33, 24, 38));
    widget->setGraphicsEffect(effect);
}

QString avatarColor(int id)
{
    static const char* colors[] = {"#C8431A", "#2F7D5B", "#3C6E9E", "#8A5A9E", "#B8791F", "#5D6B3C"};
    return QString::fromLatin1(colors[qAbs(id) % 6]);
}

inline qint16 decodeMuLaw(quint8 u)
{
    u = static_cast<quint8>(~u);
    int t = ((u & 0x0F) << 3) + 0x84;
    t <<= ((u & 0x70) >> 4);
    return static_cast<qint16>((u & 0x80) ? (0x84 - t) : (t - 0x84));
}
}

FFMeetingWindow::FFMeetingWindow(FFCapWindow* capWindow_, QWidget* parent)
    : QWidget(parent), capWindow(capWindow_)
{
    setWindowFlags(Qt::Window);
    setWindowTitle(QStringLiteral("videocapture 远程会议"));
    setWindowIcon(QIcon(QStringLiteral(":/image/icon.svg")));
    setMinimumSize(640, 600);
    setObjectName(QStringLiteral("FFMeetingWindow"));

    stack = new QStackedWidget(this);
    stack->setStyleSheet(QStringLiteral("QStackedWidget{background:transparent;}"));
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    root->addWidget(stack);

    // 首次打开会议模块需要加载界面和多媒体组件，期间主动让出事件循环，
    // 让主窗口上的“正在打开远程会议…”遮罩能继续旋转而不是卡成静态画面。
    auto pumpEvents = [](){
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    };

    setupPage = buildSetupPage();
    pumpEvents();
    roomPage = buildRoomPage();
    pumpEvents();
    stack->addWidget(setupPage);
    stack->addWidget(roomPage);
    stack->setCurrentWidget(setupPage);

    clockTimer = new QTimer(this);
    clockTimer->setInterval(1000);
    connect(clockTimer, &QTimer::timeout, this, &FFMeetingWindow::updateClock);

    loadDeviceOptions();
    pumpEvents();
    updateSetupSummary();
    // 音频输出设备初始化较慢（首次还会加载 QtMultimedia），延迟到进入会议室后再做，
    // 避免拖慢会议模块打开速度。initAudio() 仍由 enterRoom()/首次播放语音时调用。

    if(capWindow){
        connect(capWindow, &FFCapWindow::devicesUpdated, this, [this](){
            loadDeviceOptions();
            updateSetupSummary();
        });
        connect(capWindow, &FFCapWindow::meetingMediaStateChanged, this, [this](bool mic, bool camera){
            if(!inMeeting){
                return;
            }
            bool changed = false;
            if(shareMic != mic){
                shareMic = mic;
                changed = true;
                appendSystem(mic ? QStringLiteral("麦克风已开启") : QStringLiteral("麦克风打开失败或已关闭"));
            }
            if(shareCamera != camera){
                shareCamera = camera;
                changed = true;
                appendSystem(camera ? QStringLiteral("摄像头已开启") : QStringLiteral("摄像头打开失败或已关闭"));
            }
            if(changed){
                sharedSummary = capWindow->meetingShareSummary();
                updateHostAvUi();
                renderMembers();
            }
        });
    }

    if(QScreen* screen = QGuiApplication::primaryScreen()){
        const QRect avail = screen->availableGeometry();
        const int w = qMin(1220, qMax(1040, avail.width() - 80));
        const int h = qMin(820, qMax(680, avail.height() - 80));
        resize(w, h);
        move(avail.x() + qMax(0, (avail.width() - w) / 2),
             avail.y() + qMax(0, (avail.height() - h) / 2));
    }
    else{
        resize(1200, 800);
    }
}

FFMeetingWindow::~FFMeetingWindow()
{
    disconnectClient();
    if(audioSink){
        audioSink->stop();
    }
    tiles.clear();
}

void FFMeetingWindow::paintEvent(QPaintEvent* event)
{
    QWidget::paintEvent(event);
    QPainter painter(this);
    painter.fillRect(rect(), QColor(QStringLiteral("#F8F5EE")));
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(43, 33, 24, 18));
    const int step = 22;
    for(int y = step / 2; y < height(); y += step){
        for(int x = step / 2; x < width(); x += step){
            painter.drawEllipse(QPointF(x, y), 1.0, 1.0);
        }
    }
}

void FFMeetingWindow::closeEvent(QCloseEvent* event)
{
    if(inMeeting){
        disconnectClient();
        inMeeting = false;
        if(clockTimer){
            clockTimer->stop();
        }
        if(capWindow){
            capWindow->endMeetingFromModule();
        }
    }
    emit closedByUser();
    event->accept();
}

// ============================================================
// 准备页
// ============================================================
QWidget* FFMeetingWindow::buildSetupPage()
{
    auto* page = new QWidget(this);
    page->setObjectName(QStringLiteral("meetingSetupPage"));
    auto* root = new QVBoxLayout(page);
    root->setContentsMargins(20, 18, 20, 18);
    root->setSpacing(12);

    auto* header = new QHBoxLayout();
    header->setSpacing(12);
    auto* logo = new QLabel(page);
    logo->setFixedSize(36, 36);
    logo->setPixmap(QIcon(QStringLiteral(":/image/icon.svg")).pixmap(34, 34));
    auto* titleCol = new QVBoxLayout();
    titleCol->setSpacing(1);
    auto* title = new QLabel(QStringLiteral("远程会议"), page);
    title->setStyleSheet(QStringLiteral("font-size:18pt;font-weight:800;color:#2B2118;background:transparent;"));
    auto* sub = new QLabel(QStringLiteral("创建会议、选择共享内容，参会者用浏览器打开链接即可加入"), page);
    sub->setStyleSheet(QStringLiteral("font-size:9pt;color:#6B6257;background:transparent;"));
    titleCol->addWidget(title);
    titleCol->addWidget(sub);
    header->addWidget(logo);
    header->addLayout(titleCol);
    header->addStretch();
    auto* serverChip = new QLabel(QStringLiteral("WebRTC 低延迟 · 自动生成会议密钥"), page);
    serverChip->setStyleSheet(QStringLiteral(
            "background:#FFFDF8;border:2px solid #2B2118;border-radius:10px;padding:6px 12px;"
            "font-size:8.5pt;font-weight:700;color:#2B2118;"));
    header->addWidget(serverChip, 0, Qt::AlignVCenter);
    root->addLayout(header);

    auto* body = new QHBoxLayout();
    body->setSpacing(16);

    // ---------- 左：共享内容 ----------
    auto* leftCard = new QFrame(page);
    leftCard->setObjectName(QStringLiteral("setupSourceCard"));
    leftCard->setStyleSheet(QStringLiteral(
            "QFrame#setupSourceCard{background:#FFFDF8;border:2px solid #2B2118;border-radius:16px;}"));
    addHardShadow(leftCard, 6);
    auto* left = new QVBoxLayout(leftCard);
    left->setContentsMargins(22, 18, 22, 18);
    left->setSpacing(8);

    auto* shareTitle = new QLabel(QStringLiteral("共享内容"), leftCard);
    shareTitle->setStyleSheet(QStringLiteral("font-size:12pt;font-weight:800;color:#2B2118;background:transparent;"));
    auto* shareSub = new QLabel(QStringLiteral("选择参会者能看到和听到的内容；不共享屏幕时可以只共享摄像头"), leftCard);
    shareSub->setWordWrap(true);
    shareSub->setStyleSheet(QStringLiteral("font-size:8.5pt;color:#6B6257;background:transparent;"));
    left->addWidget(shareTitle);
    left->addWidget(shareSub);
    left->addSpacing(6);

    auto makeHint = [](const QString& text, QWidget* parent){
        auto* hint = new QLabel(text, parent);
        hint->setWordWrap(true);
        hint->setStyleSheet(QStringLiteral("color:#6B6257;font-size:8.5pt;margin-left:24px;background:transparent;"));
        return hint;
    };

    screenBox = new FFWarmCheckBox(leftCard);
    screenBox->setText(QStringLiteral("共享屏幕（主显示器）"));
    screenBox->setChecked(true);
    screenBox->setCursor(Qt::PointingHandCursor);
    screenBox->setStyleSheet(QStringLiteral("QCheckBox{font-size:10pt;font-weight:700;color:#2B2118;}"));
    left->addWidget(screenBox);
    left->addWidget(makeHint(QStringLiteral("参会者将看到你当前整个主显示器的画面，适合演示操作、文档或代码。"), leftCard));

    auto* cameraRow = new QHBoxLayout();
    cameraRow->setSpacing(10);
    cameraBox = new FFWarmCheckBox(leftCard);
    cameraBox->setText(QStringLiteral("共享摄像头"));
    cameraBox->setCursor(Qt::PointingHandCursor);
    cameraBox->setStyleSheet(QStringLiteral("QCheckBox{font-size:10pt;font-weight:700;color:#2B2118;}"));
    cameraCombo = new QComboBox(leftCard);
    cameraCombo->setMinimumHeight(32);
    cameraCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    cameraRow->addWidget(cameraBox);
    cameraRow->addWidget(cameraCombo, 1);
    left->addLayout(cameraRow);
    left->addWidget(makeHint(QStringLiteral("和屏幕同时勾选时，摄像头会以画中画叠加在屏幕画面角落；只勾选摄像头时只共享摄像头。"), leftCard));

    auto* micRow = new QHBoxLayout();
    micRow->setSpacing(10);
    micBox = new FFWarmCheckBox(leftCard);
    micBox->setText(QStringLiteral("麦克风"));
    micBox->setCursor(Qt::PointingHandCursor);
    micBox->setStyleSheet(QStringLiteral("QCheckBox{font-size:10pt;font-weight:700;color:#2B2118;}"));
    micCombo = new QComboBox(leftCard);
    micCombo->setMinimumHeight(32);
    micCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    micRow->addWidget(micBox);
    micRow->addWidget(micCombo, 1);
    left->addLayout(micRow);
    left->addWidget(makeHint(QStringLiteral("开启后，参会者可以听到你说话的声音。"), leftCard));

    audioBox = new FFWarmCheckBox(leftCard);
    audioBox->setText(QStringLiteral("共享电脑声音（桌面音频）"));
    audioBox->setChecked(true);
    audioBox->setCursor(Qt::PointingHandCursor);
    audioBox->setStyleSheet(QStringLiteral("QCheckBox{font-size:10pt;font-weight:700;color:#2B2118;}"));
    left->addWidget(audioBox);
    left->addWidget(makeHint(QStringLiteral("参会者可以听到你电脑里播放的视频、音乐或会议声音，不需要额外虚拟声卡。"), leftCard));

    left->addSpacing(6);
    auto* summaryBox = new QFrame(leftCard);
    summaryBox->setStyleSheet(QStringLiteral(
            "QFrame{background:#F6F1E7;border:2px dashed #C8B9A5;border-radius:10px;}"));
    auto* summaryLayout = new QVBoxLayout(summaryBox);
    summaryLayout->setContentsMargins(12, 8, 12, 8);
    summaryLayout->setSpacing(2);
    auto* summaryTitle = new QLabel(QStringLiteral("参会者将看到 / 听到"), summaryBox);
    summaryTitle->setStyleSheet(QStringLiteral("color:#6B6257;font-size:8pt;background:transparent;border:none;"));
    setupSummary = new QLabel(summaryBox);
    setupSummary->setWordWrap(true);
    setupSummary->setStyleSheet(QStringLiteral("color:#2B2118;font-size:9.5pt;font-weight:700;background:transparent;border:none;"));
    summaryLayout->addWidget(summaryTitle);
    summaryLayout->addWidget(setupSummary);
    left->addWidget(summaryBox);
    left->addStretch();

    // ---------- 右：名字与开始 ----------
    auto* rightCard = new QFrame(page);
    rightCard->setObjectName(QStringLiteral("setupInfoCard"));
    rightCard->setStyleSheet(QStringLiteral(
            "QFrame#setupInfoCard{background:#FFFDF8;border:2px solid #2B2118;border-radius:16px;}"));
    addHardShadow(rightCard, 6);
    rightCard->setMinimumWidth(296);
    rightCard->setMaximumWidth(360);
    auto* right = new QVBoxLayout(rightCard);
    right->setContentsMargins(22, 18, 22, 18);
    right->setSpacing(8);

    auto* nameTitle = new QLabel(QStringLiteral("我的名字"), rightCard);
    nameTitle->setStyleSheet(QStringLiteral("font-size:12pt;font-weight:800;color:#2B2118;background:transparent;"));
    auto* nameSub = new QLabel(QStringLiteral("参会者在成员列表和聊天里看到的名字"), rightCard);
    nameSub->setStyleSheet(QStringLiteral("font-size:8.5pt;color:#6B6257;background:transparent;"));
    nameEdit = new QLineEdit(rightCard);
    nameEdit->setText(QStringLiteral("主持人"));
    nameEdit->setMaxLength(16);
    nameEdit->setPlaceholderText(QStringLiteral("请输入你的名字"));
    nameEdit->setMinimumHeight(38);
    nameEdit->setStyleSheet(QStringLiteral(
            "QLineEdit{font-size:11pt;font-weight:700;background:#FFFDF8;border:2px solid #2B2118;"
            "border-radius:10px;padding:4px 10px;color:#2B2118;}"));
    right->addWidget(nameTitle);
    right->addWidget(nameSub);
    right->addWidget(nameEdit);
    right->addSpacing(8);

    auto* infoBox = new QFrame(rightCard);
    infoBox->setStyleSheet(QStringLiteral(
            "QFrame{background:#F6F1E7;border:2px solid #2B2118;border-radius:12px;}"));
    auto* infoLayout = new QVBoxLayout(infoBox);
    infoLayout->setContentsMargins(12, 10, 12, 10);
    auto* infoLabel = new QLabel(QStringLiteral(
            "<b>创建会议后会自动生成：</b><br>"
            "· 12 位会议密钥<br>"
            "· 浏览器加入链接（HTTPS）<br><br>"
            "参会者无需安装软件：打开链接、填写名字和密钥，就能看共享内容、听声音，"
            "也可以开麦、开摄像头和发文字聊天。"), infoBox);
    infoLabel->setWordWrap(true);
    infoLabel->setTextFormat(Qt::RichText);
    infoLabel->setStyleSheet(QStringLiteral("background:transparent;border:none;color:#4A4036;font-size:9pt;line-height:150%;"));
    infoLayout->addWidget(infoLabel);
    right->addWidget(infoBox);

    setupNotice = new QLabel(rightCard);
    setupNotice->setWordWrap(true);
    setupNotice->setStyleSheet(QStringLiteral("color:#2F7D5B;font-size:9pt;font-weight:700;background:transparent;"));
    setupNotice->hide();
    right->addWidget(setupNotice);

    setupError = new QLabel(rightCard);
    setupError->setWordWrap(true);
    setupError->setStyleSheet(QStringLiteral(
            "color:#B3261E;background:#FFF1EF;border:2px solid #B3261E;border-radius:8px;"
            "padding:6px 8px;font-size:9pt;"));
    setupError->hide();
    right->addWidget(setupError);
    right->addStretch();

    startBtn = new QPushButton(QStringLiteral("创建并开始会议"), rightCard);
    startBtn->setMinimumHeight(52);
    startBtn->setCursor(Qt::PointingHandCursor);
    startBtn->setStyleSheet(QString::fromLatin1(kOrangeBtnStyle));
    startBtn->setDefault(true);
    backBtn = new QPushButton(QStringLiteral("返回主界面"), rightCard);
    backBtn->setMinimumHeight(36);
    backBtn->setCursor(Qt::PointingHandCursor);
    backBtn->setStyleSheet(QString::fromLatin1(kGhostBtnStyle));
    right->addWidget(startBtn);
    right->addWidget(backBtn);

    body->addWidget(leftCard, 3);
    body->addWidget(rightCard, 2);
    root->addLayout(body, 1);

    connect(screenBox, &QCheckBox::toggled, this, [this](bool){ updateSetupSummary(); });
    connect(audioBox, &QCheckBox::toggled, this, [this](bool){ updateSetupSummary(); });
    connect(cameraBox, &QCheckBox::toggled, this, [this](bool checked){
        if(cameraCombo){
            cameraCombo->setEnabled(checked && cameraCombo->count() > 0 && !cameraCombo->currentData().toString().isEmpty());
        }
        updateSetupSummary();
    });
    connect(micBox, &QCheckBox::toggled, this, [this](bool checked){
        if(micCombo){
            micCombo->setEnabled(checked && micCombo->count() > 0 && !micCombo->currentData().toString().isEmpty());
        }
        updateSetupSummary();
    });
    connect(cameraCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int){ updateSetupSummary(); });
    connect(micCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int){ updateSetupSummary(); });
    connect(startBtn, &QPushButton::clicked, this, &FFMeetingWindow::onStartClicked);
    connect(backBtn, &QPushButton::clicked, this, &FFMeetingWindow::close);
    connect(nameEdit, &QLineEdit::returnPressed, this, &FFMeetingWindow::onStartClicked);

    return page;
}

void FFMeetingWindow::loadDeviceOptions()
{
    if(capWindow == nullptr){
        return;
    }
    if(cameraCombo){
        const QString previous = cameraCombo->currentData().toString();
        const auto options = capWindow->cameraDeviceOptions();
        QSignalBlocker blocker(cameraCombo);
        cameraCombo->clear();
        for(const auto& option : options){
            cameraCombo->addItem(option.first, option.second);
        }
        if(options.isEmpty()){
            cameraCombo->addItem(QStringLiteral("未检测到摄像头设备"), QString());
        }
        else{
            const int idx = cameraCombo->findData(previous);
            if(idx >= 0){
                cameraCombo->setCurrentIndex(idx);
            }
        }
        const bool usable = !options.isEmpty();
        if(cameraBox){
            cameraBox->setEnabled(usable);
            if(!usable && cameraBox->isChecked()){
                QSignalBlocker boxBlocker(cameraBox);
                cameraBox->setChecked(false);
            }
        }
        cameraCombo->setEnabled(usable && cameraBox && cameraBox->isChecked());
    }
    if(micCombo){
        const QString previous = micCombo->currentData().toString();
        const auto options = capWindow->microphoneDeviceOptions();
        QSignalBlocker blocker(micCombo);
        micCombo->clear();
        for(const auto& option : options){
            micCombo->addItem(option.first, option.second);
        }
        if(options.isEmpty()){
            micCombo->addItem(QStringLiteral("未检测到麦克风设备"), QString());
        }
        else{
            const int idx = micCombo->findData(previous);
            if(idx >= 0){
                micCombo->setCurrentIndex(idx);
            }
        }
        const bool usable = !options.isEmpty();
        if(micBox){
            micBox->setEnabled(usable);
            if(!usable && micBox->isChecked()){
                QSignalBlocker boxBlocker(micBox);
                micBox->setChecked(false);
            }
        }
        micCombo->setEnabled(usable && micBox && micBox->isChecked());
    }
}

QString FFMeetingWindow::sourceSummaryText() const
{
    QStringList parts;
    if(screenBox && screenBox->isChecked()){
        parts << QStringLiteral("主显示器屏幕");
    }
    if(cameraBox && cameraBox->isChecked() && cameraCombo && !cameraCombo->currentData().toString().isEmpty()){
        parts << QStringLiteral("摄像头（%1）").arg(cameraCombo->currentText());
    }
    if(micBox && micBox->isChecked() && micCombo && !micCombo->currentData().toString().isEmpty()){
        parts << QStringLiteral("麦克风（%1）").arg(micCombo->currentText());
    }
    if(audioBox && audioBox->isChecked()){
        parts << QStringLiteral("电脑声音");
    }
    return parts.join(QStringLiteral(" + "));
}

void FFMeetingWindow::updateSetupSummary()
{
    if(setupSummary == nullptr){
        return;
    }
    const QString summary = sourceSummaryText();
    setupSummary->setText(summary.isEmpty()
                          ? QStringLiteral("还没有选择共享内容，请至少勾选“共享屏幕”或“共享摄像头”")
                          : summary);
}

void FFMeetingWindow::prepareSetup(const QString& notice)
{
    inMeeting = false;
    if(clockTimer){
        clockTimer->stop();
    }
    if(setupError){
        setupError->hide();
        setupError->clear();
    }
    if(setupNotice){
        if(notice.trimmed().isEmpty()){
            setupNotice->hide();
        }
        else{
            setupNotice->setText(notice);
            setupNotice->show();
        }
    }
    loadDeviceOptions();
    updateSetupSummary();
    if(stack){
        stack->setCurrentWidget(setupPage);
    }
    setWindowTitle(QStringLiteral("videocapture 远程会议"));
    if(nameEdit){
        nameEdit->setFocus();
        nameEdit->selectAll();
    }
}

void FFMeetingWindow::onStartClicked()
{
    if(capWindow == nullptr || inMeeting){
        return;
    }
    const QString name = nameEdit ? nameEdit->text().trimmed().left(16) : QStringLiteral("主持人");
    if(name.isEmpty()){
        setupError->setText(QStringLiteral("请先填写你的名字，方便参会者在成员列表里看到你。"));
        setupError->show();
        if(nameEdit){
            nameEdit->setFocus();
        }
        return;
    }
    const bool useScreen = screenBox && screenBox->isChecked();
    const bool useCamera = cameraBox && cameraBox->isChecked();
    const bool useMic = micBox && micBox->isChecked();
    const bool useAudio = audioBox && audioBox->isChecked();
    if(!useScreen && !useCamera){
        setupError->setText(QStringLiteral("请至少勾选“共享屏幕”或“共享摄像头”中的一项，否则参会者看不到任何画面。"));
        setupError->show();
        return;
    }
    const QString cameraUrl = useCamera && cameraCombo ? cameraCombo->currentData().toString() : QString();
    const QString micUrl = useMic && micCombo ? micCombo->currentData().toString() : QString();
    if(useCamera && cameraUrl.isEmpty()){
        setupError->setText(QStringLiteral("未检测到可用的摄像头，请刷新设备或取消勾选“共享摄像头”。"));
        setupError->show();
        return;
    }
    if(useMic && micUrl.isEmpty()){
        setupError->setText(QStringLiteral("未检测到可用的麦克风，请取消勾选“麦克风”后再开始会议。"));
        setupError->show();
        return;
    }
    setupError->hide();
    if(startBtn){
        startBtn->setEnabled(false);
        startBtn->setText(QStringLiteral("正在创建会议…"));
    }
    QString error;
    const bool ok = capWindow->startMeetingFromModule(name, useScreen, useCamera, cameraUrl,
                                                      useMic, micUrl, useAudio, &error);
    if(startBtn){
        startBtn->setEnabled(true);
        startBtn->setText(QStringLiteral("创建并开始会议"));
    }
    if(!ok){
        setupError->setText(error.isEmpty() ? QStringLiteral("创建会议失败") : error);
        setupError->show();
        return;
    }
    hostName = name;
    enterRoom();
}

// ============================================================
// 会议室页面
// ============================================================
QFrame* FFMeetingWindow::createTile(const QString& title, const QString& initial,
                                    QLabel** imageOut, QLabel** nameOut, bool host)
{
    auto* frame = new QFrame(this);
    frame->setObjectName(QStringLiteral("meetingTile"));
    frame->setFixedSize(150, 100);
    frame->setStyleSheet(QStringLiteral(
            "QFrame#meetingTile{background:#FFFDF8;border:2px solid #2B2118;border-radius:12px;}"));
    auto* layout = new QVBoxLayout(frame);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* image = new QLabel(frame);
    image->setFixedHeight(72);
    image->setAlignment(Qt::AlignCenter);
    if(host){
        image->setText(initial);
        image->setStyleSheet(QStringLiteral(
                "background:#FFE27A;border:none;border-bottom:2px solid #2B2118;"
                "border-top-left-radius:10px;border-top-right-radius:10px;"
                "font-size:22pt;font-weight:800;color:#2B2118;"));
    }
    else{
        image->setText(QStringLiteral("等待画面…"));
        image->setStyleSheet(QStringLiteral(
                "background:#1E1A16;border:none;border-bottom:2px solid #2B2118;"
                "border-top-left-radius:10px;border-top-right-radius:10px;"
                "font-size:8pt;color:#C9BEAF;"));
    }
    auto* name = new QLabel(title, frame);
    name->setFixedHeight(24);
    name->setAlignment(Qt::AlignCenter);
    name->setStyleSheet(QStringLiteral(
            "background:transparent;border:none;color:#2B2118;font-size:8.5pt;font-weight:700;padding:0 4px;"));
    layout->addWidget(image);
    layout->addWidget(name);
    if(imageOut){
        *imageOut = image;
    }
    if(nameOut){
        *nameOut = name;
    }
    return frame;
}

QWidget* FFMeetingWindow::buildRoomPage()
{
    auto* page = new QWidget(this);
    page->setObjectName(QStringLiteral("meetingRoomPage"));
    auto* root = new QVBoxLayout(page);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ---------- 顶栏 ----------
    auto* topBar = new QFrame(page);
    topBar->setObjectName(QStringLiteral("roomTopBar"));
    topBar->setStyleSheet(QStringLiteral(
            "QFrame#roomTopBar{background:#FFFDF8;border:none;border-bottom:2px solid #2B2118;}"));
    auto* topLayout = new QHBoxLayout(topBar);
    topLayout->setContentsMargins(14, 8, 14, 8);
    topLayout->setSpacing(8);
    auto* logo = new QLabel(topBar);
    logo->setFixedSize(28, 28);
    logo->setPixmap(QIcon(QStringLiteral(":/image/icon.svg")).pixmap(26, 26));
    auto* brand = new QLabel(QStringLiteral("videocapture 远程会议"), topBar);
    brand->setStyleSheet(QStringLiteral("font-size:12pt;font-weight:800;color:#2B2118;background:transparent;"));
    keyChip = new QLabel(QStringLiteral("会议 --------"), topBar);
    keyChip->setStyleSheet(QStringLiteral(
            "background:#FFE27A;border:2px solid #2B2118;border-radius:8px;padding:3px 10px;"
            "font-family:'Consolas','Microsoft YaHei';font-size:10pt;font-weight:800;color:#2B2118;"));
    keyCopyBtn = new QPushButton(QStringLiteral("复制"), topBar);
    keyCopyBtn->setCursor(Qt::PointingHandCursor);
    keyCopyBtn->setToolTip(QStringLiteral("复制会议房间号和密钥"));
    keyCopyBtn->setStyleSheet(QString::fromLatin1(kGhostBtnStyle));
    keyCopyBtn->setFixedHeight(30);
    metaLabel = new QLabel(QStringLiteral("正在创建会议…"), topBar);
    metaLabel->setStyleSheet(QStringLiteral("font-size:9pt;color:#6B6257;background:transparent;"));
    metaLabel->hide(); // 窄窗口下不占用顶栏，成员/主持人信息在成员列表里展示
    connectionLabel = new QLabel(topBar);
    connectionLabel->setStyleSheet(QStringLiteral("font-size:8.5pt;color:#6B6257;background:transparent;"));
    clockLabel = new QLabel(QStringLiteral("00:00"), topBar);
    clockLabel->setStyleSheet(QStringLiteral(
            "font-family:'Consolas','Courier New',monospace;font-size:11pt;font-weight:800;color:#2B2118;"
            "background:#F6F1E7;border:2px solid #2B2118;border-radius:8px;padding:3px 9px;"));
    copyBtn = new QPushButton(QStringLiteral("复制链接"), topBar);
    copyBtn->setCursor(Qt::PointingHandCursor);
    copyBtn->setToolTip(QStringLiteral("复制参会者加入会议用的浏览器链接"));
    copyBtn->setStyleSheet(QString::fromLatin1(kGhostBtnStyle));
    endBtn = new QPushButton(QStringLiteral("结束会议"), topBar);
    endBtn->setCursor(Qt::PointingHandCursor);
    endBtn->setStyleSheet(QString::fromLatin1(kDangerBtnStyle));

    topLayout->addWidget(logo);
    topLayout->addWidget(brand);
    topLayout->addWidget(keyChip);
    topLayout->addWidget(keyCopyBtn);
    topLayout->addStretch();
    topLayout->addWidget(clockLabel);
    topLayout->addWidget(copyBtn);
    topLayout->addWidget(endBtn);
    root->addWidget(topBar);

    // ---------- 主区域 ----------
    auto* mainLayout = new QHBoxLayout();
    mainLayout->setContentsMargins(14, 12, 14, 14);
    mainLayout->setSpacing(12);

    auto* leftCol = new QVBoxLayout();
    leftCol->setSpacing(12);

    // 共享状态舞台
    auto* stage = new QFrame(page);
    stage->setObjectName(QStringLiteral("meetingStage"));
    stage->setStyleSheet(QStringLiteral(
            "QFrame#meetingStage{background:#1E1A16;border:2px solid #2B2118;border-radius:18px;}"));
    addHardShadow(stage, 6);
    auto* stageLayout = new QVBoxLayout(stage);
    stageLayout->setContentsMargins(24, 16, 24, 18);
    stageLayout->setSpacing(8);

    auto* stageTop = new QHBoxLayout();
    stageTop->setSpacing(8);
    auto* liveBadge = new QLabel(QStringLiteral("● 正在共享"), stage);
    liveBadge->setStyleSheet(QStringLiteral(
            "background:#EB6834;color:#FFFFFF;border:1px solid #FFB38F;border-radius:999px;"
            "padding:3px 12px;font-size:8.5pt;font-weight:800;"));
    qualityLabel = new QLabel(QStringLiteral("WebRTC 低延迟"), stage);
    qualityLabel->setStyleSheet(QStringLiteral(
            "background:rgba(255,255,255,0.10);color:#FFE3D3;border:1px solid rgba(255,255,255,0.28);"
            "border-radius:999px;padding:3px 10px;font-size:8pt;font-weight:700;"));
    stageTop->addWidget(liveBadge);
    stageTop->addStretch();
    stageTop->addWidget(qualityLabel);
    stageLayout->addLayout(stageTop);
    stageLayout->addStretch();

    stageIcon = new QLabel(stage);
    stageIcon->setAlignment(Qt::AlignCenter);
    stageIcon->setPixmap(QIcon(QStringLiteral(":/image/inputSource.svg")).pixmap(76, 76));
    stageIcon->setStyleSheet(QStringLiteral("background:transparent;border:none;"));
    stageTitle = new QLabel(QStringLiteral("正在共享屏幕"), stage);
    stageTitle->setAlignment(Qt::AlignCenter);
    stageTitle->setStyleSheet(QStringLiteral("color:#FFF7E9;font-size:17pt;font-weight:800;background:transparent;border:none;"));
    stageCaption = new QLabel(QStringLiteral("参会者将看到你当前整个主显示器的画面"), stage);
    stageCaption->setAlignment(Qt::AlignCenter);
    stageCaption->setWordWrap(true);
    stageCaption->setStyleSheet(QStringLiteral("color:#D9CFC1;font-size:9.5pt;background:transparent;border:none;"));
    stageSources = new QLabel(stage);
    stageSources->setAlignment(Qt::AlignCenter);
    stageSources->setWordWrap(true);
    stageSources->setStyleSheet(QStringLiteral("color:#FFB38F;font-size:9pt;font-weight:700;background:transparent;border:none;"));
    stageLayout->addWidget(stageIcon, 0, Qt::AlignHCenter);
    stageLayout->addWidget(stageTitle);
    stageLayout->addWidget(stageCaption);
    stageLayout->addWidget(stageSources);
    stageLayout->addStretch();
    leftCol->addWidget(stage, 1);

    // 参会者画面条（窄窗口下可横向滚动，避免画面互相遮挡）
    tilesScroll = new QScrollArea(page);
    tilesScroll->setWidgetResizable(false);
    tilesScroll->setFrameShape(QFrame::NoFrame);
    tilesScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    tilesScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tilesScroll->setFixedHeight(122);
    tilesScroll->setStyleSheet(QStringLiteral(
            "QScrollArea{background:transparent;border:none;} QScrollArea>QWidget>QWidget{background:transparent;}"
            "QScrollBar:horizontal{height:6px;background:transparent;margin:0;}"
            "QScrollBar::handle:horizontal{background:#C8B9A5;border-radius:3px;min-width:30px;}"
            "QScrollBar::add-line:horizontal,QScrollBar::sub-line:horizontal{width:0;height:0;}"));
    tilesContainer = new QWidget(tilesScroll);
    tilesContainer->setStyleSheet(QStringLiteral("background:transparent;"));
    tilesLayout = new QHBoxLayout(tilesContainer);
    tilesLayout->setContentsMargins(0, 0, 0, 2);
    tilesLayout->setSpacing(10);
    tilesLayout->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    hostTileFrame = createTile(QStringLiteral("主持人（你）"), QStringLiteral("主"),
                               &hostTileImage, &hostTileName, true);
    tilesLayout->addWidget(hostTileFrame);
    tilesHint = new QLabel(QStringLiteral("参会者开启摄像头后，画面会显示在这里"), tilesContainer);
    tilesHint->setWordWrap(true);
    tilesHint->setFixedWidth(190);
    tilesHint->setStyleSheet(QStringLiteral("color:#6B6257;font-size:9pt;background:transparent;border:none;"));
    tilesLayout->addWidget(tilesHint);
    tilesLayout->addStretch();
    tilesScroll->setWidget(tilesContainer);
    leftCol->addWidget(tilesScroll, 0);

    // 右侧：成员 + 聊天
    auto* sideCard = new QFrame(page);
    sideCard->setObjectName(QStringLiteral("meetingSideCard"));
    sideCard->setStyleSheet(QStringLiteral(
            "QFrame#meetingSideCard{background:#FFFDF8;border:2px solid #2B2118;border-radius:16px;}"));
    addHardShadow(sideCard, 6);
    sideCard->setFixedWidth(300);
    auto* side = new QVBoxLayout(sideCard);
    side->setContentsMargins(14, 12, 14, 12);
    side->setSpacing(7);

    auto* memberHeader = new QHBoxLayout();
    auto* memberTitle = new QLabel(QStringLiteral("成员"), sideCard);
    memberTitle->setStyleSheet(QStringLiteral("font-size:11pt;font-weight:800;color:#2B2118;background:transparent;"));
    memberCountLabel = new QLabel(QStringLiteral("0 人"), sideCard);
    memberCountLabel->setStyleSheet(QStringLiteral(
            "background:#F6F1E7;border:1.5px solid #D8CFC2;border-radius:999px;padding:1px 8px;"
            "font-size:8pt;font-weight:700;color:#6B6257;"));
    memberHeader->addWidget(memberTitle);
    memberHeader->addWidget(memberCountLabel);
    memberHeader->addStretch();
    memberHeader->addWidget(connectionLabel);
    side->addLayout(memberHeader);

    auto* memberScroll = new QScrollArea(sideCard);
    memberScroll->setWidgetResizable(true);
    memberScroll->setFrameShape(QFrame::NoFrame);
    memberScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    memberScroll->setFixedHeight(190);
    memberScroll->setStyleSheet(QStringLiteral(
            "QScrollArea{background:transparent;border:none;} QScrollArea>QWidget>QWidget{background:transparent;}"));
    memberListHost = new QWidget(memberScroll);
    memberListHost->setStyleSheet(QStringLiteral("background:transparent;"));
    memberListLayout = new QVBoxLayout(memberListHost);
    memberListLayout->setContentsMargins(0, 0, 0, 0);
    memberListLayout->setSpacing(5);
    memberListLayout->setAlignment(Qt::AlignTop);
    memberScroll->setWidget(memberListHost);
    side->addWidget(memberScroll);

    auto* divider = new QFrame(sideCard);
    divider->setFixedHeight(2);
    divider->setStyleSheet(QStringLiteral("background:#E5DDCF;border:none;"));
    side->addWidget(divider);

    auto* chatTitle = new QLabel(QStringLiteral("聊天与会议动态"), sideCard);
    chatTitle->setStyleSheet(QStringLiteral("font-size:11pt;font-weight:800;color:#2B2118;background:transparent;"));
    side->addWidget(chatTitle);

    chatLog = new QTextBrowser(sideCard);
    chatLog->setOpenExternalLinks(false);
    chatLog->setOpenLinks(false);
    chatLog->setStyleSheet(QStringLiteral(
            "QTextBrowser{background:#F6F1E7;border:2px solid #2B2118;border-radius:10px;"
            "padding:6px;font-size:9pt;color:#2B2118;}"));
    side->addWidget(chatLog, 1);

    auto* chatRow = new QHBoxLayout();
    chatRow->setSpacing(6);
    chatInput = new QLineEdit(sideCard);
    chatInput->setMaxLength(500);
    chatInput->setPlaceholderText(QStringLiteral("输入消息，回车发送…"));
    chatInput->setMinimumHeight(34);
    sendBtn = new QPushButton(QStringLiteral("发送"), sideCard);
    sendBtn->setCursor(Qt::PointingHandCursor);
    sendBtn->setStyleSheet(QString::fromLatin1(kOrangeBtnStyle));
    sendBtn->setMinimumHeight(34);
    sendBtn->setEnabled(false);
    chatRow->addWidget(chatInput, 1);
    chatRow->addWidget(sendBtn);
    side->addLayout(chatRow);

    mainLayout->addLayout(leftCol, 1);
    mainLayout->addWidget(sideCard, 0);
    root->addLayout(mainLayout, 1);

    // 底部主持控制栏：麦克风 / 摄像头开关
    auto* controlBar = new QFrame(page);
    controlBar->setObjectName(QStringLiteral("roomControlBar"));
    controlBar->setStyleSheet(QStringLiteral(
            "QFrame#roomControlBar{background:#FFFDF8;border:none;border-top:2px solid #2B2118;}"));
    auto* controlLayout = new QHBoxLayout(controlBar);
    controlLayout->setContentsMargins(16, 9, 16, 10);
    controlLayout->setSpacing(10);
    avStatusLabel = new QLabel(controlBar);
    avStatusLabel->setStyleSheet(QStringLiteral(
            "font-size:9.5pt;font-weight:700;color:#6B6257;background:transparent;"));
    micToggleBtn = new QPushButton(QStringLiteral("麦克风：关"), controlBar);
    micToggleBtn->setCheckable(true);
    micToggleBtn->setCursor(Qt::PointingHandCursor);
    micToggleBtn->setStyleSheet(QString::fromLatin1(kAvToggleStyle));
    micToggleBtn->setMinimumHeight(36);
    camToggleBtn = new QPushButton(QStringLiteral("摄像头：关"), controlBar);
    camToggleBtn->setCheckable(true);
    camToggleBtn->setCursor(Qt::PointingHandCursor);
    camToggleBtn->setStyleSheet(QString::fromLatin1(kAvToggleStyle));
    camToggleBtn->setMinimumHeight(36);
    controlLayout->addWidget(avStatusLabel, 1);
    controlLayout->addWidget(micToggleBtn);
    controlLayout->addWidget(camToggleBtn);
    root->addWidget(controlBar);

    connect(copyBtn, &QPushButton::clicked, this, &FFMeetingWindow::onCopyInvite);
    connect(keyCopyBtn, &QPushButton::clicked, this, [this](){
        if(displayKey.isEmpty()){
            return;
        }
        if(QClipboard* clipboard = QApplication::clipboard()){
            clipboard->setText(displayKey);
        }
        if(keyCopyBtn){
            keyCopyBtn->setText(QStringLiteral("已复制"));
            QTimer::singleShot(1600, this, [this](){
                if(keyCopyBtn){
                    keyCopyBtn->setText(QStringLiteral("复制"));
                }
            });
        }
    });
    connect(micToggleBtn, &QPushButton::clicked, this, [this](bool checked){
        if(capWindow == nullptr){
            return;
        }
        if(capWindow->setMeetingMicEnabled(checked)){
            shareMic = checked;
            sharedSummary = capWindow->meetingShareSummary();
            appendSystem(checked ? QStringLiteral("你已开启麦克风") : QStringLiteral("你已关闭麦克风"));
        }
        else{
            shareMic = capWindow->meetingShareMic();
            appendSystem(checked ? QStringLiteral("麦克风开启失败，请检查设备是否被占用")
                                 : QStringLiteral("麦克风无法关闭"));
        }
        updateHostAvUi();
        renderMembers();
    });
    connect(camToggleBtn, &QPushButton::clicked, this, [this](bool checked){
        if(capWindow == nullptr){
            return;
        }
        if(!checked && !shareScreen){
            appendSystem(QStringLiteral("当前仅共享摄像头，关闭摄像头后参会者将看不到画面；如需关闭请同时共享屏幕"));
            shareCamera = capWindow->meetingShareCamera();
            updateHostAvUi();
            renderMembers();
            return;
        }
        if(capWindow->setMeetingCameraEnabled(checked)){
            shareCamera = checked;
            sharedSummary = capWindow->meetingShareSummary();
            appendSystem(checked ? QStringLiteral("你已开启摄像头，参会者可以看到你") : QStringLiteral("你已关闭摄像头"));
        }
        else{
            shareCamera = capWindow->meetingShareCamera();
            appendSystem(checked ? QStringLiteral("摄像头开启失败，请检查设备是否可用")
                                 : QStringLiteral("摄像头无法关闭"));
        }
        updateHostAvUi();
        renderMembers();
    });
    connect(endBtn, &QPushButton::clicked, this, &FFMeetingWindow::onEndMeetingClicked);
    connect(sendBtn, &QPushButton::clicked, this, [this](){
        if(client == nullptr || chatInput == nullptr){
            return;
        }
        const QString text = chatInput->text().trimmed();
        if(text.isEmpty()){
            return;
        }
        client->sendChat(text);
        chatInput->clear();
    });
    connect(chatInput, &QLineEdit::returnPressed, this, [this](){
        if(sendBtn){
            sendBtn->click();
        }
    });

    return page;
}

void FFMeetingWindow::resetRoomUi()
{
    if(clockTimer){
        clockTimer->stop();
    }
    if(chatLog){
        chatLog->clear();
    }
    if(chatInput){
        chatInput->clear();
    }
    // 移除参会者画面
    for(auto it = tiles.constBegin(); it != tiles.constEnd(); ++it){
        if(it.value() && it.value()->frame){
            if(tilesLayout){
                tilesLayout->removeWidget(it.value()->frame);
            }
            it.value()->frame->deleteLater();
            delete it.value();
        }
    }
    tiles.clear();
    names.clear();
    previousNames.clear();
    audioState.clear();
    videoState.clear();
    guestIds.clear();
    rosterInitialized = false;
    updateTilesPlaceholder();
    updateTilesContainerSize();
    if(sendBtn){
        sendBtn->setEnabled(false);
    }
}

void FFMeetingWindow::enterRoom()
{
    if(capWindow == nullptr){
        return;
    }
    inMeeting = true;
    displayKey = capWindow->meetingDisplayKey();
    roomKey = capWindow->meetingRawKey();
    joinUrl = capWindow->meetingJoinUrl();
    hostName = capWindow->meetingHostName();
    sharedSummary = capWindow->meetingShareSummary();
    shareScreen = capWindow->meetingShareScreen();
    shareCamera = capWindow->meetingShareCamera();
    shareMic = capWindow->meetingShareMic();
    shareAudio = capWindow->meetingShareAudio();

    resetRoomUi();
    const QString displayHostName = hostName.isEmpty() ? QStringLiteral("主持人") : hostName;
    names.insert(0, displayHostName);
    if(hostTileImage){
        hostTileImage->setText(displayHostName.left(1).toUpper());
    }
    if(hostTileName){
        hostTileName->setText(QStringLiteral("%1（你）").arg(displayHostName));
    }
    meetingStartMs = QDateTime::currentMSecsSinceEpoch();
    if(clockLabel){
        clockLabel->setText(QStringLiteral("00:00"));
    }

    if(shareScreen){
        stageTitle->setText(QStringLiteral("正在共享屏幕"));
        stageCaption->setText(shareCamera
                              ? QStringLiteral("参会者将看到你的主显示器，右下角叠加你的摄像头画面")
                              : QStringLiteral("参会者将看到你当前整个主显示器的画面"));
    }
    else{
        stageTitle->setText(QStringLiteral("正在共享摄像头"));
        stageCaption->setText(QStringLiteral("参会者将看到你的摄像头画面"));
    }
    stageSources->setText(QStringLiteral("共享内容：%1").arg(sharedSummary));
    updateRoomHeader();
    updateHostAvUi();
    renderMembers();
    updateTilesPlaceholder();
    setConnectionMessage(QStringLiteral("正在连接会议服务器…"), false);
    appendSystem(QStringLiteral("会议已创建，把会议密钥和加入链接发给对方即可开始"));
    appendSystem(QStringLiteral("会议密钥：%1 · 加入链接：%2").arg(displayKey, joinUrl));
    appendSystem(QStringLiteral("成员进出、聊天消息都会显示在这里；底部可随时开关麦克风和摄像头"));
    if(stack){
        stack->setCurrentWidget(roomPage);
    }
    if(clockTimer){
        clockTimer->start();
    }
    connectClient();
    // 会议室显示后再初始化音频输出，避免首次打开时阻塞界面
    if(!audioInitTried){
        QTimer::singleShot(0, this, [this](){
            if(!audioInitTried){
                initAudio();
            }
        });
    }
}

void FFMeetingWindow::updateRoomHeader()
{
    if(keyChip){
        keyChip->setText(QStringLiteral("会议 %1").arg(displayKey));
        keyChip->setToolTip(QStringLiteral("会议房间号和密钥：%1").arg(displayKey));
    }
    if(metaLabel){
        metaLabel->setText(QStringLiteral("主持人：%1 · 成员 %2 人").arg(hostName).arg(names.size()));
    }
    if(memberCountLabel){
        memberCountLabel->setText(QStringLiteral("%1 人").arg(names.size()));
    }
    setWindowTitle(QStringLiteral("videocapture 远程会议 · %1").arg(displayKey));
}

void FFMeetingWindow::updateHostAvUi()
{
    const QString displayHostName = hostName.isEmpty() ? QStringLiteral("主持人") : hostName;
    if(micToggleBtn){
        const QSignalBlocker blocker(micToggleBtn);
        micToggleBtn->setChecked(shareMic);
        micToggleBtn->setText(shareMic ? QStringLiteral("麦克风：开") : QStringLiteral("麦克风：关"));
        micToggleBtn->setToolTip(shareMic ? QStringLiteral("点击关闭麦克风") : QStringLiteral("点击开启麦克风"));
    }
    if(camToggleBtn){
        const QSignalBlocker blocker(camToggleBtn);
        camToggleBtn->setChecked(shareCamera);
        camToggleBtn->setText(shareCamera ? QStringLiteral("摄像头：开") : QStringLiteral("摄像头：关"));
        camToggleBtn->setToolTip(shareCamera ? QStringLiteral("点击关闭摄像头") : QStringLiteral("点击开启摄像头"));
    }
    if(stageSources){
        stageSources->setText(QStringLiteral("共享内容：%1").arg(sharedSummary));
    }
    if(stageTitle && stageCaption){
        if(shareScreen){
            stageTitle->setText(QStringLiteral("正在共享屏幕"));
            stageCaption->setText(shareCamera
                                  ? QStringLiteral("参会者将看到你的主显示器，右下角叠加你的摄像头画面")
                                  : QStringLiteral("参会者将看到你当前整个主显示器的画面"));
        }
        else{
            stageTitle->setText(QStringLiteral("正在共享摄像头"));
            stageCaption->setText(QStringLiteral("参会者将看到你的摄像头画面"));
        }
    }
    if(avStatusLabel){
        QString text = QStringLiteral("你正在共享：%1").arg(sharedSummary);
        if(!shareMic && !shareAudio){
            text += QStringLiteral(" · 参会者暂时听不到你的声音");
        }
        avStatusLabel->setText(text);
    }
    if(hostTileImage){
        if(shareCamera){
            hostTileImage->setText(QStringLiteral("摄像头已开"));
            hostTileImage->setStyleSheet(QStringLiteral(
                    "background:#FFE27A;border:none;border-bottom:2px solid #2B2118;"
                    "border-top-left-radius:10px;border-top-right-radius:10px;"
                    "font-size:10.5pt;font-weight:800;color:#2B2118;"));
        }
        else{
            hostTileImage->setText(displayHostName.left(1).toUpper());
            hostTileImage->setStyleSheet(QStringLiteral(
                    "background:#FFE27A;border:none;border-bottom:2px solid #2B2118;"
                    "border-top-left-radius:10px;border-top-right-radius:10px;"
                    "font-size:22pt;font-weight:800;color:#2B2118;"));
        }
    }
    if(hostTileName){
        hostTileName->setText(QStringLiteral("%1（你）").arg(displayHostName));
    }
}

void FFMeetingWindow::updateClock()
{
    if(!inMeeting || clockLabel == nullptr){
        return;
    }
    const qint64 elapsed = qMax<qint64>(0, (QDateTime::currentMSecsSinceEpoch() - meetingStartMs) / 1000);
    const qint64 h = elapsed / 3600;
    const qint64 m = (elapsed % 3600) / 60;
    const qint64 s = elapsed % 60;
    clockLabel->setText(h > 0
                        ? QStringLiteral("%1:%2:%3").arg(h, 2, 10, QLatin1Char('0'))
                              .arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0'))
                        : QStringLiteral("%1:%2").arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0')));
}

void FFMeetingWindow::setConnectionMessage(const QString& text, bool ok)
{
    if(connectionLabel == nullptr){
        return;
    }
    connectionLabel->setText(text);
    connectionLabel->setStyleSheet(QStringLiteral("font-size:8.5pt;font-weight:700;background:transparent;color:%1;")
                                   .arg(ok ? QStringLiteral("#2F7D5B") : QStringLiteral("#C8431A")));
}

void FFMeetingWindow::onCopyInvite()
{
    if(joinUrl.isEmpty()){
        return;
    }
    if(QClipboard* clipboard = QApplication::clipboard()){
        clipboard->setText(joinUrl);
    }
    if(copyBtn){
        copyBtn->setText(QStringLiteral("已复制"));
        QTimer::singleShot(1600, this, [this](){
            if(copyBtn){
                copyBtn->setText(QStringLiteral("复制链接"));
            }
        });
    }
}

void FFMeetingWindow::onEndMeetingClicked()
{
    if(!inMeeting){
        return;
    }
    disconnectClient();
    inMeeting = false;
    if(clockTimer){
        clockTimer->stop();
    }
    if(capWindow){
        capWindow->endMeetingFromModule();
    }
    emit closedByUser();
}

void FFMeetingWindow::handleMeetingStartFailed(const QString& reason)
{
    if(!inMeeting){
        return;
    }
    disconnectClient();
    inMeeting = false;
    if(clockTimer){
        clockTimer->stop();
    }
    if(stack){
        stack->setCurrentWidget(setupPage);
    }
    if(setupNotice){
        setupNotice->hide();
    }
    if(setupError){
        setupError->setText(QStringLiteral("会议启动失败：%1").arg(reason));
        setupError->show();
    }
    show();
    raise();
    activateWindow();
}

// ============================================================
// 会议连接、成员、聊天与音视频
// ============================================================
void FFMeetingWindow::connectClient()
{
    if(capWindow == nullptr){
        return;
    }
    disconnectClient();
    client = new FFMeetingClient(this);
    connect(client, &FFMeetingClient::connected, this, [this](){
        setConnectionMessage(QStringLiteral("已连接会议服务"), true);
        appendSystem(QStringLiteral("已连接会议服务器，等待参会者加入…"));
    });
    connect(client, &FFMeetingClient::disconnected, this, [this](){
        setConnectionMessage(QStringLiteral("连接已断开"), false);
        appendSystem(QStringLiteral("与会议服务器的连接已断开，请检查网络后重新发起会议"));
        if(sendBtn){
            sendBtn->setEnabled(false);
        }
    });
    connect(client, &FFMeetingClient::errorOccurred, this, [this](const QString& message){
        setConnectionMessage(QStringLiteral("连接失败"), false);
        appendSystem(message);
    });
    connect(client, &FFMeetingClient::rosterReceived, this, [this](const QJsonArray& participants){
        applyRoster(participants);
    });
    connect(client, &FFMeetingClient::chatReceived, this, [this](const QString& from, const QString& text){
        appendChat(from, text);
    });
    connect(client, &FFMeetingClient::audioReceivedFrom, this, [this](int id, const QByteArray& mulaw){
        if(id > 0 && !audioState.value(id, false)){
            audioState.insert(id, true);
            renderMembers();
        }
        playGuestAudio(mulaw);
    });
    connect(client, &FFMeetingClient::videoReceived, this, [this](int id, const QByteArray& jpeg){
        showGuestVideo(id, jpeg);
    });
    connect(client, &FFMeetingClient::mediaStateReceived, this, [this](int id, bool audio, bool video){
        if(id <= 0){
            return;
        }
        if(audioState.value(id, false) != audio){
            audioState.insert(id, audio);
            renderMembers();
        }
        if(videoState.value(id, false) != video){
            videoState.insert(id, video);
            if(!video){
                if(Tile* tile = tiles.value(id, nullptr)){
                    if(tile->image){
                        tile->image->setPixmap(QPixmap());
                        tile->image->setText(QStringLiteral("摄像头已关闭"));
                    }
                }
            }
            renderMembers();
        }
    });

    QUrl viewer(joinUrl);
    QUrl ws;
    ws.setScheme(QStringLiteral("ws"));
    ws.setHost(viewer.host());
    ws.setPort(8886);
    ws.setPath(QStringLiteral("/ws"));
    client->connectToRoom(ws, roomKey, hostName);
}

void FFMeetingWindow::disconnectClient()
{
    if(client){
        client->disconnectFromRoom();
        client->deleteLater();
        client = nullptr;
    }
    if(sendBtn){
        sendBtn->setEnabled(false);
    }
}

void FFMeetingWindow::applyRoster(const QJsonArray& participants)
{
    QHash<int, QString> newNames;
    QSet<int> newGuests;
    for(const QJsonValue& value : participants){
        if(!value.isObject()){
            continue;
        }
        const QJsonObject obj = value.toObject();
        const int id = obj.value(QStringLiteral("id")).toInt(-1);
        if(id < 0){
            continue;
        }
        QString name = obj.value(QStringLiteral("name")).toString();
        if(name.isEmpty()){
            name = (id == 0) ? (hostName.isEmpty() ? QStringLiteral("主持人") : hostName)
                             : QStringLiteral("访客%1").arg(id);
        }
        newNames.insert(id, name);
        if(id > 0){
            newGuests.insert(id);
        }
    }
    if(!rosterInitialized){
        rosterInitialized = true;
        appendSystem(QStringLiteral("当前会议成员 %1 人%2")
                     .arg(newNames.size())
                     .arg(newNames.size() <= 1 ? QStringLiteral("（等待参会者加入）") : QString()));
    }
    else{
        for(auto it = newNames.constBegin(); it != newNames.constEnd(); ++it){
            const int id = it.key();
            if(id <= 0){
                continue;
            }
            if(!previousNames.contains(id)){
                appendSystem(QStringLiteral("%1 加入了会议（当前 %2 人）")
                             .arg(it.value()).arg(newNames.size()));
            }
            else if(previousNames.value(id) != it.value()){
                appendSystem(QStringLiteral("%1 改名为 %2").arg(previousNames.value(id), it.value()));
            }
        }
        for(auto it = previousNames.constBegin(); it != previousNames.constEnd(); ++it){
            const int id = it.key();
            if(id <= 0 || newNames.contains(id)){
                continue;
            }
            appendSystem(QStringLiteral("%1 离开了会议（当前 %2 人）")
                         .arg(it.value()).arg(newNames.size()));
        }
    }
    previousNames = newNames;
    names = newNames;
    guestIds = newGuests;

    // 移除已经离开的参会者画面
    QList<int> stale;
    for(auto it = tiles.constBegin(); it != tiles.constEnd(); ++it){
        if(!guestIds.contains(it.key())){
            stale.append(it.key());
        }
    }
    for(int id : stale){
        Tile* tile = tiles.take(id);
        if(tile){
            if(tilesLayout){
                tilesLayout->removeWidget(tile->frame);
            }
            tile->frame->deleteLater();
            delete tile;
        }
        audioState.remove(id);
        videoState.remove(id);
    }
    updateRoomHeader();
    renderMembers();
    updateTilesPlaceholder();
    updateTilesContainerSize();
}

QString FFMeetingWindow::shortShareSummary() const
{
    QStringList parts;
    if(shareScreen) parts << QStringLiteral("屏幕");
    if(shareCamera) parts << QStringLiteral("摄像头");
    if(shareMic) parts << QStringLiteral("麦克风");
    if(shareAudio) parts << QStringLiteral("电脑声音");
    return parts.isEmpty() ? QStringLiteral("屏幕") : parts.join(QStringLiteral(" + "));
}

void FFMeetingWindow::renderMembers()
{
    if(memberListLayout == nullptr){
        return;
    }
    while(QLayoutItem* item = memberListLayout->takeAt(0)){
        if(item->widget()){
            item->widget()->deleteLater();
        }
        delete item;
    }
    QList<int> order;
    if(names.contains(0)){
        order.append(0);
    }
    QList<int> guests = guestIds.values();
    std::sort(guests.begin(), guests.end());
    for(int id : guests){
        order.append(id);
    }
    if(order.isEmpty()){
        auto* empty = new QLabel(QStringLiteral("等待成员加入…"), memberListHost);
        empty->setStyleSheet(QStringLiteral("color:#6B6257;font-size:9pt;background:transparent;"));
        memberListLayout->addWidget(empty);
        return;
    }
    for(int id : order){
        const QString name = names.value(id, id == 0 ? QStringLiteral("主持人") : QStringLiteral("访客%1").arg(id));
        auto* row = new QFrame(memberListHost);
        row->setObjectName(QStringLiteral("memberRow"));
        const bool isHost = (id == 0);
        row->setStyleSheet(isHost
                           ? QStringLiteral("QFrame#memberRow{background:#FFF4D6;border:1.5px solid #2B2118;border-radius:10px;}")
                           : QStringLiteral("QFrame#memberRow{background:#F6F1E7;border:1.5px solid #D8CFC2;border-radius:10px;}"));
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(7, 5, 8, 5);
        rowLayout->setSpacing(8);
        auto* avatar = new QLabel(name.left(1).toUpper(), row);
        avatar->setFixedSize(30, 30);
        avatar->setAlignment(Qt::AlignCenter);
        avatar->setStyleSheet(QStringLiteral(
                "background:%1;border:none;border-radius:15px;color:#FFFFFF;font-size:11pt;font-weight:800;")
                .arg(avatarColor(id)));
        auto* textCol = new QVBoxLayout();
        textCol->setSpacing(1);
        auto* nameRow = new QHBoxLayout();
        nameRow->setSpacing(5);
        auto* nameLabel = new QLabel(isHost ? QStringLiteral("%1（你）").arg(name) : name, row);
        nameLabel->setStyleSheet(QStringLiteral("color:#2B2118;font-size:9.5pt;font-weight:800;background:transparent;"));
        nameRow->addWidget(nameLabel);
        if(isHost){
            auto* role = new QLabel(QStringLiteral("主持人"), row);
            role->setStyleSheet(QStringLiteral(
                    "background:#FFE27A;border:1px solid #2B2118;border-radius:5px;padding:0 4px;"
                    "color:#2B2118;font-size:7.5pt;font-weight:800;"));
            nameRow->addWidget(role);
        }
        nameRow->addStretch();
        QString stateText;
        if(isHost){
            // 成员列表使用简短共享项，完整设备名在共享区展示，避免窄窗口下文字被裁掉
            stateText = QStringLiteral("正在共享：%1").arg(shortShareSummary());
        }
        else{
            QStringList states;
            states << QStringLiteral("已加入会议");
            if(videoState.value(id, false)){
                states << QStringLiteral("摄像头已开");
            }
            if(audioState.value(id, false)){
                states << QStringLiteral("麦克风已开");
            }
            stateText = states.join(QStringLiteral(" · "));
        }
        auto* stateLabel = new QLabel(stateText, row);
        stateLabel->setStyleSheet(QStringLiteral("color:#6B6257;font-size:8pt;background:transparent;"));
        stateLabel->setWordWrap(true);
        textCol->addLayout(nameRow);
        textCol->addWidget(stateLabel);
        rowLayout->addWidget(avatar, 0, Qt::AlignVCenter);
        rowLayout->addLayout(textCol, 1);
        memberListLayout->addWidget(row);
    }
}

void FFMeetingWindow::appendChat(const QString& from, const QString& text)
{
    if(chatLog == nullptr){
        return;
    }
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm"));
    if(from.isEmpty()){
        chatLog->append(QStringLiteral(
                "<div style='margin:3px 0;color:#7D7265;font-size:8.5pt;'>"
                "<span style='color:#A89C8D;font-size:8pt;'>[%1]</span> %2</div>")
                            .arg(stamp, text.toHtmlEscaped()));
    }
    else{
        chatLog->append(QStringLiteral(
                "<div style='margin:3px 0;'><span style='color:#A89C8D;font-size:8pt;'>[%1]</span> "
                "<span style='color:#C8431A;font-weight:700;'>%2：</span>"
                "<span style='color:#2B2118;'>%3</span></div>")
                            .arg(stamp, from.toHtmlEscaped(), text.toHtmlEscaped()));
    }
    if(QScrollBar* bar = chatLog->verticalScrollBar()){
        bar->setValue(bar->maximum());
    }
}

void FFMeetingWindow::appendSystem(const QString& text)
{
    appendChat(QString(), text);
}

FFMeetingWindow::Tile* FFMeetingWindow::ensureTile(int id)
{
    if(tiles.contains(id)){
        return tiles.value(id);
    }
    if(tiles.size() >= 6){
        return nullptr;
    }
    const QString name = names.value(id, QStringLiteral("访客%1").arg(id));
    QLabel* image = nullptr;
    QLabel* nameLabel = nullptr;
    QFrame* frame = createTile(name, name.left(1), &image, &nameLabel, false);
    if(tilesLayout){
        tilesLayout->insertWidget(tilesLayout->count() - 1, frame);
    }
    auto* tile = new Tile();
    tile->frame = frame;
    tile->image = image;
    tile->name = nameLabel;
    tiles.insert(id, tile);
    updateTilesPlaceholder();
    updateTilesContainerSize();
    return tile;
}

void FFMeetingWindow::showGuestVideo(int id, const QByteArray& jpeg)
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
    tile->name->setText(names.value(id, QStringLiteral("访客%1").arg(id)));
    if(!videoState.value(id, false)){
        videoState.insert(id, true);
        renderMembers();
    }
}

void FFMeetingWindow::updateTilesPlaceholder()
{
    if(tilesHint == nullptr){
        return;
    }
    if(tiles.isEmpty()){
        tilesHint->setText(guestIds.isEmpty()
                           ? QStringLiteral("等待参会者加入会议…")
                           : QStringLiteral("参会者已加入 · 摄像头未开启"));
        tilesHint->show();
    }
    else{
        tilesHint->hide();
    }
    updateTilesContainerSize();
}

void FFMeetingWindow::updateTilesContainerSize()
{
    if(tilesContainer == nullptr || tilesLayout == nullptr){
        return;
    }
    tilesLayout->activate();
    const QSize hint = tilesLayout->sizeHint();
    const int vpW = (tilesScroll && tilesScroll->viewport()) ? tilesScroll->viewport()->width() : hint.width();
    const int vpH = (tilesScroll && tilesScroll->viewport()) ? tilesScroll->viewport()->height() : hint.height();
    tilesContainer->resize(qMax(hint.width(), vpW), qMax(hint.height(), vpH));
}

void FFMeetingWindow::initAudio()
{
    audioInitTried = true;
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
        audioSink->setBufferSize(48000 * 2 * audioChannels / 5);
        audioDevice = audioSink->start();
        audioReady = (audioDevice != nullptr && audioSink->error() == QAudio::NoError);
    }
    catch(...){
        audioReady = false;
    }
}

void FFMeetingWindow::playGuestAudio(const QByteArray& mulaw)
{
    if(!audioInitTried){
        initAudio();
    }
    if(audioMuted || !audioReady || audioDevice == nullptr || mulaw.isEmpty()){
        return;
    }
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
        return;
    }
    audioDevice->write(out);
}
