#ifndef FFWARMCHECKBOX_H
#define FFWARMCHECKBOX_H

#include <QCheckBox>

class QVariantAnimation;
class QEasingCurve;
class QMouseEvent;
class QEnterEvent;
class QPaintEvent;
class QEvent;

// 暖纸风自绘复选框：圆角方框 + 橙色勾选填充 + 勾选/弹跳/按压涟漪动画
class FFWarmCheckBox : public QCheckBox
{
    Q_OBJECT
public:
    explicit FFWarmCheckBox(QWidget* parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    bool hitButton(const QPoint& pos) const override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    void onToggled(bool checked);
    void animateMember(QVariantAnimation* anim, double* member, double target, int ms, QEasingCurve curve);

private:
    QVariantAnimation* hoverAnim = nullptr;
    QVariantAnimation* checkAnim = nullptr;
    QVariantAnimation* popAnim = nullptr;
    QVariantAnimation* pulseAnim = nullptr;

    double hover = 0.0;
    double checkProgress = 0.0;
    double pop = 0.0;
    double pulse = 1.0;
};

#endif // FFWARMCHECKBOX_H
