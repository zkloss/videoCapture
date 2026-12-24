#include "ffclickfx.h"
#include "ffwarmcheckbox.h"
#include <QAbstractButton>
#include <QPushButton>
#include <QRadioButton>
#include <QCheckBox>
#include <QWidget>
#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVariantAnimation>
#include <QGraphicsEffect>
#include <cmath>
#include <algorithm>

namespace {

// 只做缩放、不改变布局的按钮按压效果
class FFScaleEffect : public QGraphicsEffect
{
public:
    explicit FFScaleEffect(QObject* parent = nullptr) : QGraphicsEffect(parent) {}

    qreal scale() const { return m_scale; }
    void setScale(qreal s)
    {
        if(qFuzzyCompare(m_scale, s)){
            return;
        }
        m_scale = s;
        update();
    }

protected:
    void draw(QPainter* painter) override
    {
        QPoint offset;
        const QPixmap pixmap = sourcePixmap(Qt::LogicalCoordinates, &offset, QGraphicsEffect::NoPad);
        if(pixmap.isNull()){
            return;
        }
        const qreal dpr = pixmap.devicePixelRatio() > 0 ? pixmap.devicePixelRatio() : 1.0;
        const QRectF logical(offset.x(), offset.y(), pixmap.width() / dpr, pixmap.height() / dpr);
        const QPointF center = logical.center();

        painter->save();
        painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter->translate(center);
        painter->scale(m_scale, m_scale);
        painter->translate(-center);
        painter->drawPixmap(offset, pixmap);
        painter->restore();
    }

    QRectF boundingRectFor(const QRectF& rect) const override
    {
        const qreal d = std::max(0.0, m_scale - 1.0);
        return rect.adjusted(-rect.width() * d / 2.0 - 2.0,
                             -rect.height() * d / 2.0 - 2.0,
                             rect.width() * d / 2.0 + 2.0,
                             rect.height() * d / 2.0 + 2.0);
    }

private:
    qreal m_scale = 1.0;
};

class FFRippleWidget : public QWidget
{
public:
    FFRippleWidget(QWidget* host, QPointF pressPos, QColor color, int radius)
        : QWidget(host), origin(pressPos), rippleColor(color), cornerRadius(radius)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setFocusPolicy(Qt::NoFocus);

        anim = new QVariantAnimation(this);
        anim->setStartValue(0.0);
        anim->setEndValue(1.0);
        anim->setDuration(380);
        anim->setEasingCurve(QEasingCurve::OutQuad);
        connect(anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
            progress = v.toDouble();
            update();
        });
        connect(anim, &QVariantAnimation::finished, this, [this]() {
            hide();
            deleteLater();
        });
        anim->start();
        show();
        raise();
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        QPainterPath clip;
        clip.addRoundedRect(QRectF(rect()), cornerRadius, cornerRadius);
        p.setClipPath(clip);

        QColor c = rippleColor;
        const double fade = std::clamp(1.0 - progress, 0.0, 1.0);
        c.setAlphaF(std::clamp(rippleColor.alphaF() * fade, 0.0, 1.0));
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        const qreal dx = std::max(origin.x(), qreal(width()) - origin.x());
        const qreal dy = std::max(origin.y(), qreal(height()) - origin.y());
        const double maxR = std::sqrt(dx * dx + dy * dy) * 1.05;
        const double r = std::max(2.0, maxR * (0.08 + 0.92 * progress));
        p.drawEllipse(origin, r, r);
    }

private:
    QPointF origin;
    QColor rippleColor;
    int cornerRadius = 10;
    double progress = 0.0;
    QVariantAnimation* anim = nullptr;
};

}

FFClickFx::FFClickFx(QAbstractButton* button_, int cornerRadius_)
    : QObject(button_), button(button_), cornerRadius(cornerRadius_)
{
    if(button_ == nullptr){
        return;
    }
    auto* effect = new FFScaleEffect(button_);
    scaleEffect = effect;
    button_->setGraphicsEffect(effect);

    scaleAnim = new QVariantAnimation(this);
    connect(scaleAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        if(scaleEffect){
            static_cast<FFScaleEffect*>(scaleEffect)->setScale(v.toDouble());
        }
    });
    button_->installEventFilter(this);
    button_->setProperty("ffClickFx", true);
}

void FFClickFx::install(QAbstractButton* button, int cornerRadius)
{
    if(button == nullptr || button->property("ffClickFx").toBool()){
        return;
    }
    new FFClickFx(button, cornerRadius);
}

void FFClickFx::installFor(QWidget* root)
{
    if(root == nullptr){
        return;
    }
    const auto buttons = root->findChildren<QAbstractButton*>();
    for(QAbstractButton* b : buttons){
        if(b == nullptr){
            continue;
        }
        if(qobject_cast<FFWarmCheckBox*>(b)){
            continue;
        }
        // 普通复选框由 FFWarmCheckBox 自己绘制动效；这里只处理按钮与分段单选
        if(qobject_cast<QCheckBox*>(b) && !qobject_cast<QPushButton*>(b)){
            continue;
        }
        const int radius = b->property("fxRadius").isValid() ? b->property("fxRadius").toInt() : -1;
        install(b, radius);
    }
}

int FFClickFx::resolveRadius() const
{
    if(cornerRadius >= 0){
        return cornerRadius;
    }
    if(button == nullptr){
        return 10;
    }
    const QString name = button->objectName();
    if(name == QStringLiteral("startBtn") || name == QStringLiteral("stopBtn")){
        return std::min(button->width(), button->height()) / 2;
    }
    if(qobject_cast<QRadioButton*>(button.data())){
        return 9;
    }
    if(name == QStringLiteral("minimizeBtn") || name == QStringLiteral("maximizeBtn")
        || name == QStringLiteral("closeBtn")){
        return 8;
    }
    if(name == QStringLiteral("browseBtn") || name == QStringLiteral("refreshDevicesBtn")){
        return 8;
    }
    return 10;
}

void FFClickFx::startRipple(QPointF pos)
{
    if(button == nullptr || button->window() == nullptr){
        return;
    }
    QWidget* host = button->window();
    const QPoint hostPos = button->mapTo(host, QPoint(0, 0));
    const QRect geo(hostPos, button->size());

    bool lightRipple = false;
    const QString name = button->objectName();
    if(name == QStringLiteral("startBtn") || name == QStringLiteral("barPauseBtn")){
        lightRipple = true;
    }
    if(qobject_cast<QRadioButton*>(button.data()) && button->isChecked()){
        lightRipple = true;
    }
    const QColor color = lightRipple ? QColor(255, 255, 255, 190) : QColor(235, 104, 52, 105);

    auto* ripple = new FFRippleWidget(host, pos, color, resolveRadius());
    ripple->setGeometry(geo);
    ripple->show();
    ripple->raise();
}

bool FFClickFx::eventFilter(QObject* watched, QEvent* event)
{
    if(watched != button || button == nullptr){
        return QObject::eventFilter(watched, event);
    }
    const QEvent::Type type = event->type();
    if(type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick){
        auto* mouse = static_cast<QMouseEvent*>(event);
        if(mouse->button() == Qt::LeftButton && button->isEnabled()){
            startRipple(mouse->position());
            if(scaleEffect && scaleAnim){
                auto* eff = static_cast<FFScaleEffect*>(scaleEffect);
                scaleAnim->stop();
                scaleAnim->setStartValue(eff->scale());
                scaleAnim->setEndValue(0.93);
                scaleAnim->setDuration(90);
                scaleAnim->setEasingCurve(QEasingCurve::OutCubic);
                scaleAnim->start();
            }
        }
    }
    else if(type == QEvent::MouseButtonRelease){
        auto* mouse = static_cast<QMouseEvent*>(event);
        if(mouse->button() == Qt::LeftButton && scaleEffect && scaleAnim){
            auto* eff = static_cast<FFScaleEffect*>(scaleEffect);
            scaleAnim->stop();
            QEasingCurve back(QEasingCurve::OutBack);
            back.setOvershoot(1.35);
            scaleAnim->setStartValue(eff->scale());
            scaleAnim->setEndValue(1.0);
            scaleAnim->setDuration(240);
            scaleAnim->setEasingCurve(back);
            scaleAnim->start();
        }
    }
    return QObject::eventFilter(watched, event);
}
