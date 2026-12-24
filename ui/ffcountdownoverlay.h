#ifndef FFCOUNTDOWNOVERLAY_H
#define FFCOUNTDOWNOVERLAY_H

#include <QWidget>

class QVariantAnimation;

// 录制前悬浮在整个桌面上的倒计时圆牌：
// 独立置顶、不抢焦点、鼠标穿透，主窗口最小化到后台时仍然可见
class FFCountdownOverlay : public QWidget
{
    Q_OBJECT
public:
    explicit FFCountdownOverlay(QWidget *parent = nullptr);

    void showCountdown(int seconds);
    void setCountdown(int seconds);
    void hideOverlay();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void startPulse();

    int countdownValue = 3;
    double pulseProgress = 1.0;
    QVariantAnimation* pulseAnim = nullptr;
};

#endif // FFCOUNTDOWNOVERLAY_H
