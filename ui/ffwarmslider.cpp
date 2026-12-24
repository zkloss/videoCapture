#include "ffwarmslider.h"
#include <QVariantAnimation>
#include <QPainter>
#include <QPainterPath>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QEnterEvent>
#include <QWheelEvent>
#include <QFontMetricsF>
#include <QEvent>
#include <cmath>
#include <algorithm>

namespace {
constexpr int SLIDER_HEIGHT = 28;
constexpr double TRACK_H = 10.0;
constexpr double PILL_W = 42.0;
constexpr double HANDLE_R = 8.5;

QColor mixColor(const QColor& a, const QColor& b, double t)
{
    t = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t,
                            a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t,
                            a.alphaF() + (b.alphaF() - a.alphaF()) * t);
}
}

FFWarmSlider::FFWarmSlider(QWidget* parent)
    : QSlider(Qt::Horizontal, parent)
{
    setMinimumHeight(SLIDER_HEIGHT);
    setMaximumHeight(SLIDER_HEIGHT);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    displayValue = value();

    auto makeAnim = [this](double* member, int ms, QEasingCurve::Type curve) -> QVariantAnimation* {
        auto* anim = new QVariantAnimation(this);
        anim->setDuration(ms);
        anim->setEasingCurve(curve);
        connect(anim, &QVariantAnimation::valueChanged, this, [this, member](const QVariant& v) {
            *member = v.toDouble();
            update();
        });
        return anim;
    };

    hoverAnim = makeAnim(&hover, 140, QEasingCurve::OutCubic);
    pressAnim = makeAnim(&press, 110, QEasingCurve::OutCubic);
    pulseAnim = makeAnim(&pulse, 280, QEasingCurve::OutCubic);
    valueAnim = makeAnim(&displayValue, 110, QEasingCurve::OutCubic);
    pillAnim = makeAnim(&pillPulse, 190, QEasingCurve::OutCubic);

    connect(this, &QAbstractSlider::valueChanged, this, &FFWarmSlider::onValueChanged);
}

QSize FFWarmSlider::sizeHint() const
{
    return QSize(190, SLIDER_HEIGHT);
}

QSize FFWarmSlider::minimumSizeHint() const
{
    return QSize(110, SLIDER_HEIGHT);
}

double FFWarmSlider::trackLeft() const
{
    return 12.0;
}

double FFWarmSlider::trackRight() const
{
    return std::max(trackLeft() + 24.0, static_cast<double>(width()) - PILL_W - 12.0);
}

double FFWarmSlider::valueToX(double v) const
{
    const double span = static_cast<double>(maximum() - minimum());
    double t = span > 0.0 ? (v - minimum()) / span : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    return trackLeft() + (trackRight() - trackLeft()) * t;
}

int FFWarmSlider::xToValue(double x) const
{
    const double span = trackRight() - trackLeft();
    double t = span > 0.0 ? (x - trackLeft()) / span : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    return minimum() + static_cast<int>(std::lround(t * (maximum() - minimum())));
}

void FFWarmSlider::updateValueFromX(double x)
{
    const int v = std::clamp(xToValue(x), minimum(), maximum());
    if(v != value()){
        setValue(v);
    }
    else{
        displayValue = value();
        update();
    }
}

QString FFWarmSlider::valueText() const
{
    if(maximum() == 100 && minimum() == 0){
        return QString::number(qRound(displayValue)) + QStringLiteral("%");
    }
    return QString::number(qRound(displayValue));
}

void FFWarmSlider::animateMember(QVariantAnimation* anim, double* member, double target, int ms, QEasingCurve curve)
{
    anim->stop();
    anim->setStartValue(*member);
    anim->setEndValue(target);
    anim->setDuration(ms);
    anim->setEasingCurve(curve);
    anim->start();
}

void FFWarmSlider::onValueChanged(int value)
{
    if(dragging){
        valueAnim->stop();
        displayValue = value;
    }
    else{
        valueAnim->stop();
        valueAnim->setStartValue(displayValue);
        valueAnim->setEndValue(static_cast<double>(value));
        valueAnim->setDuration(110);
        valueAnim->setEasingCurve(QEasingCurve::OutCubic);
        valueAnim->start();
    }
    // 数值胶囊轻微弹跳，拖动/点击都有反馈
    pillAnim->stop();
    pillAnim->setStartValue(1.0);
    pillAnim->setEndValue(0.0);
    pillAnim->setDuration(190);
    pillAnim->setEasingCurve(QEasingCurve::OutCubic);
    pillAnim->start();
    update();
}

void FFWarmSlider::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const bool enabled = isEnabled();
    const double h = height();
    const double cy = h / 2.0;
    const double lx = trackLeft();
    const double rx = trackRight();
    const QRectF track(lx, cy - TRACK_H / 2.0, rx - lx, TRACK_H);

    // ---------- 轨道 ----------
    {
        QLinearGradient trackGrad(track.topLeft(), track.bottomLeft());
        if(enabled){
            trackGrad.setColorAt(0.0, QColor("#F4EBDC"));
            trackGrad.setColorAt(1.0, QColor("#EADFCB"));
        }
        else{
            trackGrad.setColorAt(0.0, QColor("#F1EAD9"));
            trackGrad.setColorAt(1.0, QColor("#ECE3D1"));
        }
        p.setPen(QPen(enabled ? QColor("#2B2118") : QColor("#C9BFAF"), 1.5));
        p.setBrush(trackGrad);
        p.drawRoundedRect(track, TRACK_H / 2.0, TRACK_H / 2.0);
    }

    const double hx = valueToX(displayValue);
    const double radius = HANDLE_R + 1.2 * hover - 1.1 * press;

    // ---------- 已填充部分：无描边渐变，随轨道内沿裁圆角 ----------
    {
        const QRectF inner = track.adjusted(1.6, 1.6, -1.6, -1.6);
        const double fillRight = std::clamp(hx, inner.left(), inner.right());
        if(enabled && fillRight > inner.left() + 0.5){
            QPainterPath clipPath;
            clipPath.addRoundedRect(inner, inner.height() / 2.0, inner.height() / 2.0);
            p.save();
            p.setClipPath(clipPath);
            QLinearGradient fillGrad(QPointF(inner.left(), 0), QPointF(inner.right(), 0));
            if(dragging || pressed){
                fillGrad.setColorAt(0.0, QColor("#F89B69"));
                fillGrad.setColorAt(1.0, QColor("#EF6B38"));
            }
            else{
                fillGrad.setColorAt(0.0, QColor("#F28B57"));
                fillGrad.setColorAt(1.0, QColor("#EB6834"));
            }
            p.setPen(Qt::NoPen);
            p.setBrush(fillGrad);
            p.drawRect(QRectF(inner.left(), inner.top(), fillRight - inner.left(), inner.height()));
            // 顶部一条淡淡高光，让填充看起来更有层次
            p.setBrush(QColor(255, 255, 255, 45));
            p.drawRect(QRectF(inner.left(), inner.top(), fillRight - inner.left(), inner.height() * 0.42));
            p.restore();
        }
        else if(!enabled){
            // 禁用状态不绘制亮色填充
        }
    }

    // 轨道右端的极小端点装饰，收口更干净
    if(enabled){
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(43, 33, 24, 40));
        p.drawEllipse(QPointF(rx - 1.6, cy), 1.1, 1.1);
    }

    // ---------- 按压波纹 ----------
    if(pulse < 1.0){
        const double maxR = radius + 12.0;
        const double r = radius + 3.0 + (maxR - radius - 3.0) * pulse;
        QColor ring(235, 104, 52, static_cast<int>(120 * (1.0 - pulse)));
        p.setPen(QPen(ring, 2.0));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(hx, cy), r, r);
    }

    // ---------- 手柄 ----------
    {
        const QPointF center(hx, cy);
        // 柔和投影
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(43, 33, 24, enabled ? 45 : 20));
        p.drawEllipse(center + QPointF(0.0, 1.4), radius - 0.4, radius - 0.4);

        QColor handleFill = enabled ? QColor("#FFFDF8") : QColor("#F1EAD9");
        if(enabled){
            handleFill = mixColor(handleFill, QColor("#FFE27A"), std::max(hover, press));
        }
        p.setPen(QPen(enabled ? QColor("#2B2118") : QColor("#C9BFAF"), 2.0));
        p.setBrush(handleFill);
        p.drawEllipse(center, radius, radius);

        // 中心橙点：手柄的视觉重心
        if(enabled){
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#EB6834"));
            p.drawEllipse(center, 2.6 + 0.5 * std::max(hover, press), 2.6 + 0.5 * std::max(hover, press));
        }
    }

    // ---------- 右侧数值胶囊 ----------
    {
        const bool active = dragging || pressed;
        const double grow = 1.4 + 1.6 * pillPulse;
        QRectF pill(width() - PILL_W, cy - 10.0, PILL_W, 20.0);
        pill.adjust(-grow, -grow * 0.5, 0.0, grow * 0.5);

        QColor fill = enabled ? QColor("#FFFDF8") : QColor("#F1EAD9");
        QColor border = enabled ? QColor("#2B2118") : QColor("#C9BFAF");
        QColor textColor = enabled ? QColor("#2B2118") : QColor("#8A8175");
        if(enabled){
            fill = mixColor(fill, QColor("#FFF1C2"), hover);
            if(active){
                fill = QColor("#EB6834");
                textColor = QColor("#FFFFFF");
            }
        }
        p.setPen(QPen(border, 1.5));
        p.setBrush(fill);
        p.drawRoundedRect(pill, 10.0, 10.0);

        QFont f = font();
        f.setPointSizeF(std::min(8.5, f.pointSizeF() > 0 ? f.pointSizeF() - 0.5 : 8.5));
        f.setBold(true);
        p.setFont(f);
        p.setPen(textColor);
        p.drawText(pill, Qt::AlignCenter, valueText());
    }
}

void FFWarmSlider::mousePressEvent(QMouseEvent* event)
{
    if(event->button() == Qt::LeftButton && isEnabled()){
        dragging = true;
        pressed = true;
        setSliderDown(true);

        pulseAnim->stop();
        pulseAnim->setStartValue(0.0);
        pulseAnim->setEndValue(1.0);
        pulseAnim->setDuration(280);
        pulseAnim->setEasingCurve(QEasingCurve::OutCubic);
        pulseAnim->start();

        animateMember(pressAnim, &press, 1.0, 90, QEasingCurve::OutCubic);
        updateValueFromX(event->position().x());
        event->accept();
        return;
    }
    QSlider::mousePressEvent(event);
}

void FFWarmSlider::mouseMoveEvent(QMouseEvent* event)
{
    if(dragging && (event->buttons() & Qt::LeftButton)){
        updateValueFromX(event->position().x());
        event->accept();
        return;
    }
    QSlider::mouseMoveEvent(event);
}

void FFWarmSlider::mouseReleaseEvent(QMouseEvent* event)
{
    if(event->button() == Qt::LeftButton && dragging){
        dragging = false;
        pressed = false;
        setSliderDown(false);
        animateMember(pressAnim, &press, 0.0, 170, QEasingCurve::OutCubic);
        event->accept();
        return;
    }
    QSlider::mouseReleaseEvent(event);
}

void FFWarmSlider::enterEvent(QEnterEvent* event)
{
    if(isEnabled()){
        animateMember(hoverAnim, &hover, 1.0, 140, QEasingCurve::OutCubic);
    }
    QSlider::enterEvent(event);
}

void FFWarmSlider::leaveEvent(QEvent* event)
{
    animateMember(hoverAnim, &hover, 0.0, 180, QEasingCurve::OutCubic);
    QSlider::leaveEvent(event);
}

void FFWarmSlider::wheelEvent(QWheelEvent* event)
{
    if(!isEnabled()){
        event->ignore();
        return;
    }
    const int delta = event->angleDelta().y();
    if(delta == 0){
        QSlider::wheelEvent(event);
        return;
    }
    const int step = (maximum() - minimum() > 50) ? 5 : 1;
    setValue(std::clamp(value() + (delta > 0 ? step : -step), minimum(), maximum()));
    event->accept();
}

void FFWarmSlider::changeEvent(QEvent* event)
{
    if(event->type() == QEvent::EnabledChange){
        if(!isEnabled()){
            dragging = false;
            pressed = false;
            hover = 0.0;
            press = 0.0;
            pulse = 1.0;
            hoverAnim->stop();
            pressAnim->stop();
            pulseAnim->stop();
        }
        update();
    }
    QSlider::changeEvent(event);
}
