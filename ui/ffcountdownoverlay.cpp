#include "ffcountdownoverlay.h"
#include <QPainter>
#include <QGuiApplication>
#include <QScreen>
#include <QCursor>
#include <QVariantAnimation>
#include <QEasingCurve>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

FFCountdownOverlay::FFCountdownOverlay(QWidget *parent)
    : QWidget(parent,
              Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint
                  | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus)
{
    // 无父窗口的独立置顶小窗：主窗口最小化/失去焦点不会随之隐藏
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_QuitOnClose, false);
    setFocusPolicy(Qt::NoFocus);
    resize(190, 190);

    pulseAnim = new QVariantAnimation(this);
    pulseAnim->setStartValue(0.0);
    pulseAnim->setEndValue(1.0);
    pulseAnim->setDuration(300);
    pulseAnim->setEasingCurve(QEasingCurve::OutCubic);
    connect(pulseAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        pulseProgress = v.toDouble();
        update();
    });
    connect(pulseAnim, &QVariantAnimation::finished, this, [this]() {
        pulseProgress = 1.0;
        update();
    });
#ifdef Q_OS_WIN
    // 明确标记为工具窗口（不进任务栏/Alt+Tab）且不激活、鼠标穿透
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    LONG_PTR ex = GetWindowLongPtr(hwnd, GWL_EXSTYLE);
    ex |= (WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT);
    ex &= ~WS_EX_APPWINDOW;
    SetWindowLongPtr(hwnd, GWL_EXSTYLE, ex);
#endif
}

void FFCountdownOverlay::showCountdown(int seconds)
{
    countdownValue = seconds;
    QScreen* screen = QGuiApplication::screenAt(QCursor::pos());
    if(screen == nullptr){
        screen = QGuiApplication::primaryScreen();
    }
    const QRect area = screen ? screen->geometry() : QRect(0, 0, 1920, 1080);
    move(area.center().x() - width() / 2, area.center().y() - height() / 2);
    show();
    raise();
#ifdef Q_OS_WIN
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
#endif
    update();
    startPulse();
}

void FFCountdownOverlay::setCountdown(int seconds)
{
    countdownValue = seconds;
    update();
    startPulse();
}

void FFCountdownOverlay::startPulse()
{
    if(pulseAnim == nullptr){
        return;
    }
    pulseAnim->stop();
    pulseAnim->setStartValue(0.0);
    pulseAnim->setEndValue(1.0);
    pulseAnim->setDuration(300);
    pulseAnim->setEasingCurve(QEasingCurve::OutCubic);
    pulseProgress = 0.0;
    pulseAnim->start();
}

void FFCountdownOverlay::hideOverlay()
{
    hide();
}

void FFCountdownOverlay::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF circleRect = QRectF(rect()).adjusted(3.0, 3.0, -3.0, -3.0);
    painter.setPen(QPen(QColor("#2A2622"), 4.0));
    painter.setBrush(QColor("#FFE27A"));
    painter.drawEllipse(circleRect);

    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPointSize(58);
    font.setBold(true);
    font.setStyleStrategy(QFont::PreferAntialias);
    font.setHintingPreference(QFont::PreferFullHinting);
    painter.setFont(font);
    painter.setPen(QColor("#2A2622"));

    // 每次数字跳动做一次放大回弹，让倒计时节奏更明显
    painter.save();
    const QPointF center = rect().center();
    const double scale = 1.0 + 0.15 * (1.0 - pulseProgress);
    painter.translate(center);
    painter.scale(scale, scale);
    painter.translate(-center);
    painter.drawText(rect(), Qt::AlignCenter, QString::number(countdownValue));
    painter.restore();
}
