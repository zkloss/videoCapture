#include "ffwarmcheckbox.h"
#include <QVariantAnimation>
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QEnterEvent>
#include <QFontMetrics>
#include <QEvent>
#include <algorithm>
#include <utility>

namespace {
constexpr double BOX_SIZE = 18.0;
constexpr double BOX_TEXT_GAP = 7.0;

QColor mixColor(const QColor& a, const QColor& b, double t)
{
    t = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t,
                            a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t,
                            a.alphaF() + (b.alphaF() - a.alphaF()) * t);
}
}

FFWarmCheckBox::FFWarmCheckBox(QWidget* parent)
    : QCheckBox(parent)
{
    setCursor(Qt::PointingHandCursor);
    checkProgress = isChecked() ? 1.0 : 0.0;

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
    checkAnim = makeAnim(&checkProgress, 190, QEasingCurve::OutCubic);
    popAnim = makeAnim(&pop, 260, QEasingCurve::Linear);
    pulseAnim = makeAnim(&pulse, 300, QEasingCurve::OutCubic);

    connect(this, &QCheckBox::toggled, this, &FFWarmCheckBox::onToggled);
}

QSize FFWarmCheckBox::sizeHint() const
{
    const QFontMetrics fm(font());
    const int w = static_cast<int>(BOX_SIZE + BOX_TEXT_GAP) + fm.horizontalAdvance(text()) + 2;
    const int h = std::max(24, fm.height() + 6);
    return QSize(w, h);
}

QSize FFWarmCheckBox::minimumSizeHint() const
{
    return sizeHint();
}

bool FFWarmCheckBox::hitButton(const QPoint& pos) const
{
    return rect().contains(pos);
}

void FFWarmCheckBox::animateMember(QVariantAnimation* anim, double* member, double target, int ms, QEasingCurve curve)
{
    anim->stop();
    anim->setStartValue(*member);
    anim->setEndValue(target);
    anim->setDuration(ms);
    anim->setEasingCurve(curve);
    anim->start();
}

void FFWarmCheckBox::onToggled(bool checked)
{
    animateMember(checkAnim, &checkProgress, checked ? 1.0 : 0.0, 190, QEasingCurve::OutCubic);

    // 先鼓一下再回落，让勾选有“按下去又弹回来”的手感
    popAnim->stop();
    QVariantAnimation::KeyValues keys;
    keys << std::make_pair(0.0, QVariant(0.0))
         << std::make_pair(0.35, QVariant(1.0))
         << std::make_pair(1.0, QVariant(0.0));
    popAnim->setKeyValues(keys);
    popAnim->setDuration(280);
    popAnim->start();
}

void FFWarmCheckBox::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const bool enabled = isEnabled();
    const double h = height();
    const double cy = h / 2.0;
    const QRectF box(1.0, cy - BOX_SIZE / 2.0, BOX_SIZE, BOX_SIZE);

    // ---------- 按压涟漪 ----------
    if(enabled && pulse < 1.0){
        const double spread = 1.0 + 8.0 * pulse;
        const QRectF ringRect = box.adjusted(-spread, -spread, spread, spread);
        p.setPen(QPen(QColor(235, 104, 52, static_cast<int>(120 * (1.0 - pulse))), 1.8));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(ringRect, 5.0 + spread, 5.0 + spread);
    }

    // ---------- 方框 ----------
    {
        const double scale = 1.0 + 0.14 * pop;
        const QPointF c = box.center();
        p.save();
        p.translate(c);
        p.scale(scale, scale);
        p.translate(-c);

        QColor fill = enabled ? QColor("#FFFDF8") : QColor("#F1EAD9");
        QColor border = enabled ? QColor("#2B2118") : QColor("#C9BFAF");
        if(enabled){
            fill = mixColor(fill, QColor("#FFF0C2"), hover);
            fill = mixColor(fill, QColor("#EB6834"), checkProgress);
        }
        p.setPen(QPen(border, 2.0));
        p.setBrush(fill);
        p.drawRoundedRect(box, 5.0, 5.0);

        if(checkProgress > 0.001){
            QPainterPath checkPath;
            checkPath.moveTo(c.x() - 4.5, c.y() + 0.3);
            checkPath.lineTo(c.x() - 1.4, c.y() + 3.3);
            checkPath.lineTo(c.x() + 4.8, c.y() - 3.6);
            p.setOpacity(std::clamp(checkProgress, 0.0, 1.0));
            p.setPen(QPen(QColor("#FFFFFF"), 2.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawPath(checkPath);
            p.setOpacity(1.0);
        }
        p.restore();
    }

    // ---------- 文本 ----------
    {
        QRectF textRect(BOX_SIZE + BOX_TEXT_GAP, 0.0, width() - BOX_SIZE - BOX_TEXT_GAP, h);
        QFont f = font();
        p.setFont(f);
        p.setPen(enabled ? QColor("#2B2118") : QColor("#8A8175"));
        const QString label = text();
        p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, label);
    }
}

void FFWarmCheckBox::mousePressEvent(QMouseEvent* event)
{
    if(event->button() == Qt::LeftButton && isEnabled()){
        pulseAnim->stop();
        pulseAnim->setStartValue(0.0);
        pulseAnim->setEndValue(1.0);
        pulseAnim->setDuration(300);
        pulseAnim->setEasingCurve(QEasingCurve::OutCubic);
        pulseAnim->start();
    }
    QCheckBox::mousePressEvent(event);
}

void FFWarmCheckBox::enterEvent(QEnterEvent* event)
{
    if(isEnabled()){
        animateMember(hoverAnim, &hover, 1.0, 140, QEasingCurve::OutCubic);
    }
    QCheckBox::enterEvent(event);
}

void FFWarmCheckBox::leaveEvent(QEvent* event)
{
    animateMember(hoverAnim, &hover, 0.0, 180, QEasingCurve::OutCubic);
    QCheckBox::leaveEvent(event);
}
