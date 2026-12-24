#ifndef FFWARMSLIDER_H
#define FFWARMSLIDER_H

#include <QSlider>

class QVariantAnimation;
class QEasingCurve;
class QMouseEvent;
class QEnterEvent;
class QWheelEvent;
class QPaintEvent;
class QEvent;

// 暖纸风自绘滑块：圆角轨道 + 无描边渐变填充 + 弹性圆形手柄 + 右侧数值胶囊，
// 支持悬停/按压/点击涟漪动画，点击轨道任意位置可直接跳转数值。
class FFWarmSlider : public QSlider
{
    Q_OBJECT
public:
    explicit FFWarmSlider(QWidget* parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void onValueChanged(int value);
    void animateMember(QVariantAnimation* anim, double* member, double target, int ms, QEasingCurve curve);
    double trackLeft() const;
    double trackRight() const;
    double valueToX(double v) const;
    int xToValue(double x) const;
    void updateValueFromX(double x);
    QString valueText() const;

private:
    QVariantAnimation* hoverAnim = nullptr;
    QVariantAnimation* pressAnim = nullptr;
    QVariantAnimation* pulseAnim = nullptr;
    QVariantAnimation* valueAnim = nullptr;
    QVariantAnimation* pillAnim = nullptr;

    double hover = 0.0;
    double press = 0.0;
    double pulse = 1.0;       // 0 -> 1 按压波纹扩散
    double displayValue = 0.0;
    double pillPulse = 0.0;   // 1 -> 0 数值胶囊弹一下
    bool dragging = false;
    bool pressed = false;
};

#endif // FFWARMSLIDER_H
