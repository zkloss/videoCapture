#include "ffrecordtoolbar.h"
#include "ffclickfx.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QFrame>
#include <QPainter>
#include <QMouseEvent>
#include <QGuiApplication>
#include <QScreen>
#include <QIcon>
#include <QStyle>
#include <QShowEvent>
#include <QPropertyAnimation>
#include <QEasingCurve>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
constexpr int BAR_HEIGHT = 54;

void refreshStyle(QWidget* widget)
{
    if(widget == nullptr){
        return;
    }
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}
}

FFRecordToolbar::FFRecordToolbar(QWidget *parent)
    : QWidget(parent, Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint
                       | Qt::WindowDoesNotAcceptFocus)
{
    // 无父窗口的独立置顶控制条：不跟随主窗口最小化，也不抢当前程序焦点
    setObjectName(QStringLiteral("recordToolbar"));
    setWindowTitle(QStringLiteral("录制控制条"));
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_QuitOnClose, false);
    setFocusPolicy(Qt::NoFocus);
    setMouseTracking(true);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(16, 8, 12, 8);
    layout->setSpacing(8);

    gripLabel = new QLabel(QStringLiteral("⋮⋮"), this);
    gripLabel->setObjectName(QStringLiteral("barGrip"));
    gripLabel->setAlignment(Qt::AlignCenter);
    gripLabel->setFixedWidth(18);

    statusLabel = new QLabel(QStringLiteral("● 录制中"), this);
    statusLabel->setObjectName(QStringLiteral("barStatus"));
    statusLabel->setProperty("state", QStringLiteral("recording"));
    statusLabel->setMinimumWidth(74);
    statusLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);

    timerLabel = new QLabel(elapsedText, this);
    timerLabel->setObjectName(QStringLiteral("barTimer"));
    timerLabel->setMinimumWidth(72);
    timerLabel->setAlignment(Qt::AlignCenter);

    divider = new QFrame(this);
    divider->setObjectName(QStringLiteral("barDivider"));
    divider->setFrameShape(QFrame::VLine);
    divider->setFixedSize(1, 22);

    pauseBtn = new QPushButton(QStringLiteral("暂停"), this);
    pauseBtn->setObjectName(QStringLiteral("barPauseBtn"));
    pauseBtn->setIcon(QIcon(QStringLiteral(":/image/pause.svg")));
    pauseBtn->setIconSize(QSize(15, 15));
    pauseBtn->setFixedHeight(34);
    pauseBtn->setMinimumWidth(78);
    pauseBtn->setFocusPolicy(Qt::NoFocus);
    pauseBtn->setCursor(Qt::PointingHandCursor);

    stopBtn = new QPushButton(QStringLiteral("停止"), this);
    stopBtn->setObjectName(QStringLiteral("barStopBtn"));
    stopBtn->setIcon(QIcon(QStringLiteral(":/image/stop.svg")));
    stopBtn->setIconSize(QSize(14, 14));
    stopBtn->setFixedHeight(34);
    stopBtn->setMinimumWidth(78);
    stopBtn->setFocusPolicy(Qt::NoFocus);
    stopBtn->setCursor(Qt::PointingHandCursor);

    mainBtn = new QPushButton(QStringLiteral("主界面"), this);
    mainBtn->setObjectName(QStringLiteral("barMainBtn"));
    mainBtn->setFixedHeight(34);
    mainBtn->setMinimumWidth(72);
    mainBtn->setFocusPolicy(Qt::NoFocus);
    mainBtn->setCursor(Qt::PointingHandCursor);

    // 文字与手柄不拦截鼠标，按住空白处/文字即可拖动整条控制栏
    gripLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    statusLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    timerLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    divider->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    layout->addWidget(gripLabel);
    layout->addWidget(statusLabel);
    layout->addWidget(timerLabel);
    layout->addWidget(divider);
    layout->addWidget(pauseBtn);
    layout->addWidget(stopBtn);
    layout->addWidget(mainBtn);

    setStyleSheet(QStringLiteral(
        "QLabel#barGrip { color:#8A8175; font-size:12pt; font-weight:bold; }"
        "QLabel#barStatus { color:#2B2118; font-size:10pt; font-weight:bold; background:transparent; }"
        "QLabel#barStatus[state=\"recording\"] { color:#C8431A; }"
        "QLabel#barStatus[state=\"paused\"] { color:#8A6A1C; }"
        "QLabel#barStatus[state=\"countdown\"] { color:#2B2118; }"
        "QLabel#barTimer { color:#2B2118; font-size:10pt; font-weight:bold; background:transparent; }"
        "QFrame#barDivider { background:#D8CDBB; border:none; }"
        "QPushButton#barPauseBtn, QPushButton#barStopBtn, QPushButton#barMainBtn {"
        "  background:#FFFDF8; color:#2B2118; border:2px solid #2B2118; border-radius:12px;"
        "  padding:3px 11px; font-size:9.5pt; font-weight:bold; }"
        "QPushButton#barPauseBtn { background:#FFE27A; }"
        "QPushButton#barPauseBtn:hover { background:#FFD54F; }"
        "QPushButton#barStopBtn:hover { background:#F6C7B4; }"
        "QPushButton#barMainBtn:hover { background:#FFE27A; }"
        "QPushButton#barPauseBtn:pressed, QPushButton#barStopBtn:pressed, QPushButton#barMainBtn:pressed {"
        "  background:#EB6834; color:#FFFFFF; }"
        "QPushButton#barPauseBtn:disabled { background:#EFE7D8; color:#8A8175; border-color:#C9BFAF; }"
    ));

    connect(pauseBtn, &QPushButton::clicked, this, &FFRecordToolbar::pauseClicked);
    connect(stopBtn, &QPushButton::clicked, this, &FFRecordToolbar::stopClicked);
    connect(mainBtn, &QPushButton::clicked, this, &FFRecordToolbar::showMainClicked);

    // 按钮点击涟漪 + 按压回弹
    pauseBtn->setProperty("fxRadius", 12);
    stopBtn->setProperty("fxRadius", 12);
    mainBtn->setProperty("fxRadius", 12);
    FFClickFx::install(pauseBtn);
    FFClickFx::install(stopBtn);
    FFClickFx::install(mainBtn);

    fadeAnim = new QPropertyAnimation(this, "windowOpacity", this);
    fadeAnim->setDuration(160);
    fadeAnim->setEasingCurve(QEasingCurve::OutCubic);
    connect(fadeAnim, &QPropertyAnimation::finished, this, [this]() {
        if(pendingHide){
            pendingHide = false;
            hide();
            setWindowOpacity(1.0);
        }
    });

    layout->activate();
    setFixedSize(sizeHint().width(), BAR_HEIGHT);
    applyNativeWindowStyle();
}

FFRecordToolbar::~FFRecordToolbar()
{
    if(fadeAnim){
        fadeAnim->stop();
    }
    hide();
}

void FFRecordToolbar::applyNativeWindowStyle()
{
#ifdef Q_OS_WIN
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    LONG_PTR ex = GetWindowLongPtr(hwnd, GWL_EXSTYLE);
    ex |= (WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE);
    ex &= ~WS_EX_APPWINDOW;
    SetWindowLongPtr(hwnd, GWL_EXSTYLE, ex);
    // 悬浮控制条不出现在屏幕采集/录制的视频画面中（Windows 10 2004+）
    SetWindowDisplayAffinity(hwnd, 0x00000011); // WDA_EXCLUDEFROMCAPTURE
#endif
}

void FFRecordToolbar::ensurePosition()
{
    QScreen* screen = QGuiApplication::primaryScreen();
    const QRect area = screen ? screen->availableGeometry() : QRect(0, 0, 1920, 1080);
    if(!positionInitialized || !userMoved){
        move(area.x() + (area.width() - width()) / 2, area.y() + 26);
        positionInitialized = true;
    }
    else{
        QPoint p = pos();
        const QRect limit = area;
        if(p.x() < limit.left()) p.setX(limit.left());
        if(p.y() < limit.top()) p.setY(limit.top());
        if(p.x() + width() > limit.right() + 1) p.setX(limit.right() + 1 - width());
        if(p.y() + height() > limit.bottom() + 1) p.setY(limit.bottom() + 1 - height());
        move(p);
    }
}

void FFRecordToolbar::raiseTopmost()
{
    pendingHide = false;
    if(fadeAnim){
        fadeAnim->stop();
    }
    const bool needFadeIn = !isVisible() || windowOpacity() < 0.99;
    if(needFadeIn){
        const qreal from = isVisible() ? windowOpacity() : 0.0;
        setWindowOpacity(from);
        show();
        if(fadeAnim){
            fadeAnim->setStartValue(from);
            fadeAnim->setEndValue(1.0);
            fadeAnim->setDuration(160);
            fadeAnim->setEasingCurve(QEasingCurve::OutCubic);
            fadeAnim->start();
        }
        else{
            setWindowOpacity(1.0);
        }
    }
    else{
        show();
    }
#ifdef Q_OS_WIN
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
#endif
}

void FFRecordToolbar::showCountdown(int seconds)
{
    statusLabel->setText(QStringLiteral("倒计时 %1 秒").arg(seconds));
    statusLabel->setProperty("state", QStringLiteral("countdown"));
    refreshStyle(statusLabel);
    timerLabel->setText(QStringLiteral("00:00:00"));
    pauseBtn->setEnabled(false);
    pauseBtn->setText(QStringLiteral("暂停"));
    pauseBtn->setIcon(QIcon(QStringLiteral(":/image/pause.svg")));
    stopBtn->setText(QStringLiteral("取消"));
    stopBtn->setIcon(QIcon(QStringLiteral(":/image/stop.svg")));
    ensurePosition();
    raiseTopmost();
}

void FFRecordToolbar::showRecording(bool paused, bool live, bool meeting)
{
    statusLabel->setText(paused ? QStringLiteral("已暂停")
                                : (meeting ? QStringLiteral("● 会议中")
                                           : (live ? QStringLiteral("● 推流中") : QStringLiteral("● 录制中"))));
    statusLabel->setProperty("state", paused ? QStringLiteral("paused") : QStringLiteral("recording"));
    refreshStyle(statusLabel);
    timerLabel->setText(elapsedText);
    pauseBtn->setEnabled(true);
    // 录制中点击=暂停（显示暂停图标）；已暂停点击=继续（显示播放图标 start.svg）
    pauseBtn->setText(paused ? QStringLiteral("继续") : QStringLiteral("暂停"));
    pauseBtn->setIcon(QIcon(paused ? QStringLiteral(":/image/start.svg") : QStringLiteral(":/image/pause.svg")));
    stopBtn->setText(QStringLiteral("停止"));
    stopBtn->setIcon(QIcon(QStringLiteral(":/image/stop.svg")));
    ensurePosition();
    raiseTopmost();
}

void FFRecordToolbar::setElapsed(const QString& elapsed)
{
    elapsedText = elapsed;
    if(timerLabel){
        timerLabel->setText(elapsed);
    }
}

void FFRecordToolbar::hideBar()
{
    if(!isVisible()){
        return;
    }
    pendingHide = true;
    if(fadeAnim){
        fadeAnim->stop();
        fadeAnim->setStartValue(windowOpacity());
        fadeAnim->setEndValue(0.0);
        fadeAnim->setDuration(110);
        fadeAnim->setEasingCurve(QEasingCurve::OutCubic);
        fadeAnim->start();
    }
    else{
        hide();
    }
}

bool FFRecordToolbar::isBarShown() const
{
    return isVisible();
}

void FFRecordToolbar::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF r = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
    painter.setPen(QPen(QColor("#2B2118"), 2.0));
    painter.setBrush(QColor("#F7F0DE"));
    painter.drawRoundedRect(r, 25.0, 25.0);
}

void FFRecordToolbar::mousePressEvent(QMouseEvent *event)
{
    if(event->button() == Qt::LeftButton){
        dragging = true;
        dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        setCursor(Qt::SizeAllCursor);
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void FFRecordToolbar::mouseMoveEvent(QMouseEvent *event)
{
    if(dragging && (event->buttons() & Qt::LeftButton)){
        const QPoint global = event->globalPosition().toPoint();
        QPoint target = global - dragOffset;
        QScreen* screen = QGuiApplication::screenAt(global);
        if(screen == nullptr){
            screen = QGuiApplication::primaryScreen();
        }
        if(screen){
            const QRect area = screen->availableGeometry();
            if(target.x() < area.left()) target.setX(area.left());
            if(target.y() < area.top()) target.setY(area.top());
            if(target.x() + width() > area.right() + 1) target.setX(area.right() + 1 - width());
            if(target.y() + height() > area.bottom() + 1) target.setY(area.bottom() + 1 - height());
        }
        move(target);
        userMoved = true;
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void FFRecordToolbar::mouseReleaseEvent(QMouseEvent *event)
{
    if(event->button() == Qt::LeftButton && dragging){
        dragging = false;
        unsetCursor();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}
