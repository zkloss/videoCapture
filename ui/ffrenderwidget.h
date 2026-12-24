#ifndef FFRenderWidget_H
#define FFRenderWidget_H

#include <QWidget>
#include <QMouseEvent>
#include <QPainter>
#include<QFrame>
#include<QVBoxLayout>
#include<QHash>
#include<mutex>

#include"opengl/ffglrenderwidget.h"

class FFVFilter;
class FFCapWindow;

class FFRenderWidget : public QWidget
{
    Q_OBJECT

public:
    FFRenderWidget(FFVFilter* vFilter_,int type,QWidget *parent = nullptr);
    virtual ~FFRenderWidget() override;

    bool getMoveFlag();
    void setMoveFlag(bool flag);
    // 是否允许鼠标拖动/缩放该预览窗（单路铺满预览时禁用，避免误拖导致画面抖动/闪屏）
    void setInteractive(bool flag);
    bool isInteractive() const { return interactive; }
    void setFilterPos(int x,int y,int w,int h);
    void getOverlayPos(int *x,int *y,int *w,int *h);
    void calcPos();

    void setStackNumber(int number);
    int getStackNumber();
    int getType();
public slots:
    void setYUVData(AVFrame*frame);
    void setYUVData(uint8_t *yData, uint8_t *uData, uint8_t *vData, int width, int height);

public:
    double xRatio;
    double yRatio;
    double widthRatio;
    double heightRatio;
protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent* event)override;

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    void enterEvent(QEnterEvent*event)override;
#else
    void enterEvent(QEvent*event)override;
#endif
    void leaveEvent(QEvent*event)override;
private:
    int getResizeDirction(const QPoint &pos);
    FFGLRenderWidget* glRenderWidget = nullptr;

private:
    int type = 0;
    QPoint dragPos;
    QRect initialGeometry;
    int resizeDir;
    bool startFlag = true;

    bool isFoucs = false;
    bool moveFlag ;
    bool interactive = true;
    QVBoxLayout* layout = nullptr;

    FFVFilter* vFilter = nullptr;
    int overlayX;
    int overlayY;
    int overlayW;
    int overlayH;

    int stackNumber = 0;

    std::mutex mutex;
    FFCapWindow* capWindow = nullptr;

};
#endif // FFRenderWidget_H
