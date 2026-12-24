#ifndef FFCLICKFX_H
#define FFCLICKFX_H

#include <QObject>
#include <QPointer>

class QAbstractButton;
class QWidget;
class QEvent;
class QGraphicsEffect;
class QVariantAnimation;

// 通用按钮点击反馈：涟漪扩散 + 按下回弹
class FFClickFx : public QObject
{
    Q_OBJECT
public:
    // cornerRadius < 0 时按按钮类型自动判断（圆形按钮 / 分段按钮 / 普通圆角按钮）
    static void install(QAbstractButton* button, int cornerRadius = -1);
    static void installFor(QWidget* root);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    explicit FFClickFx(QAbstractButton* button, int cornerRadius);
    void startRipple(QPointF pos);
    int resolveRadius() const;

    QPointer<QAbstractButton> button;
    QGraphicsEffect* scaleEffect = nullptr;
    QVariantAnimation* scaleAnim = nullptr;
    int cornerRadius = -1;
};

#endif // FFCLICKFX_H
