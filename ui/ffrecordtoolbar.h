#ifndef FFRECORDTOOLBAR_H
#define FFRECORDTOOLBAR_H

#include <QWidget>
#include <QPoint>
#include <QString>

class QLabel;
class QPushButton;
class QFrame;
class QPropertyAnimation;

// 录制悬浮控制条：独立置顶小窗，主窗口最小化/切到其他程序时仍可暂停、继续、停止、回到主界面
class FFRecordToolbar : public QWidget
{
    Q_OBJECT
public:
    explicit FFRecordToolbar(QWidget *parent = nullptr);
    ~FFRecordToolbar() override;

    void showCountdown(int seconds);
    void showRecording(bool paused, bool live, bool meeting = false);
    void setElapsed(const QString& elapsed);
    void hideBar();
    bool isBarShown() const;

signals:
    void pauseClicked();
    void stopClicked();
    void showMainClicked();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void applyNativeWindowStyle();
    void ensurePosition();
    void raiseTopmost();
    QString elapsedText = QStringLiteral("00:00:00");

    QLabel* gripLabel = nullptr;
    QLabel* statusLabel = nullptr;
    QLabel* timerLabel = nullptr;
    QFrame* divider = nullptr;
    QPushButton* pauseBtn = nullptr;
    QPushButton* stopBtn = nullptr;
    QPushButton* mainBtn = nullptr;
    QPropertyAnimation* fadeAnim = nullptr;
    bool pendingHide = false;

    bool dragging = false;
    bool positionInitialized = false;
    bool userMoved = false;
    QPoint dragOffset;
};

#endif // FFRECORDTOOLBAR_H
