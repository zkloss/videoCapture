#include "ffcapheaderwidget.h"

#include<QPainter>
#include<QMouseEvent>
#include<QWindow>
#include"ffcapwindow.h"

FFCapHeaderWidget::FFCapHeaderWidget(QWidget *parent) :
    QWidget(parent)
{
    this->setWindowFlags(windowFlags() | Qt::FramelessWindowHint);
    setMouseTracking(true);
}

FFCapHeaderWidget::~FFCapHeaderWidget()
{
}

void FFCapHeaderWidget::paintEvent(QPaintEvent *event)
{
    QWidget::paintEvent(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    // 暖米色标题栏（留出窗口外框的墨色描边）
    painter.fillRect(this->rect().adjusted(2, 2, -2, 0), QColor("#F1EAD9"));

    // 左侧三颗"窗口按钮"彩点
    static const QColor dotColors[3] = { QColor("#E5383B"), QColor("#F2C94C"), QColor("#5FB55A") };
    for(int i = 0; i < 3; ++i){
        const QPoint center(24 + i * 18, height() / 2);
        painter.setPen(QPen(QColor("#2B2118"), 1.6));
        painter.setBrush(dotColors[i]);
        painter.drawEllipse(center, 5, 5);
    }

    // 底部墨色分隔线
    painter.setPen(QPen(QColor("#2B2118"), 2));
    painter.drawLine(2, height() - 1, width() - 2, height() - 1);
}

void FFCapHeaderWidget::mousePressEvent(QMouseEvent *event)
{
    systemOperating = false;
    if (event->button() == Qt::LeftButton) {
        FFCapWindow* capWindow = static_cast<FFCapWindow*>(this->parentWidget());
        // 最大化状态下不允许拖动/缩放窗口，避免 setGeometry 作用于最大化窗口导致闪屏与错位
        if(capWindow && (capWindow->getMaxSizeFlag() || window()->isMaximized())){
            resizeDir = NODIR;
            event->accept();
            return;
        }
        dragPos = event->globalPos() - this->parentWidget()->frameGeometry().topLeft(); // 记录鼠标按下时相对窗口左上角的偏移
        initialGeometry = this->parentWidget()->geometry(); // 记录窗口初始几何信息
        resizeDir = getResizeDirction(event->pos());

        // 顶边/顶角缩放交给系统处理，实际可拖拽区域更大也更跟手
        if(resizeDir != NODIR && !capWindow->getMaxSizeFlag() && window()->windowHandle()){
            Qt::Edges edges;
            switch (resizeDir) {
            case TOP: edges = Qt::TopEdge; break;
            case LEFT: edges = Qt::LeftEdge; break;
            case RIGHT: edges = Qt::RightEdge; break;
            case TOP_LEFT: edges = Qt::TopEdge | Qt::LeftEdge; break;
            case TOP_RIGHT: edges = Qt::TopEdge | Qt::RightEdge; break;
            default: break;
            }
            if(edges && window()->windowHandle()->startSystemResize(edges)){
                systemOperating = true;
                resizeDir = NODIR;
                event->accept();
                return;
            }
        }

        // 拖动标题栏移动窗口：交给系统原生移动，避免逐次 move() 触发整窗重绘造成卡顿
        if(resizeDir == NODIR && !capWindow->getMaxSizeFlag() && window()->windowHandle()
                && window()->windowHandle()->startSystemMove()){
            systemOperating = true;
            event->accept();
            return;
        }
        event->accept();
    }
}

void FFCapHeaderWidget::mouseMoveEvent(QMouseEvent *event)
{
    if(systemOperating){
        QWidget::mouseMoveEvent(event);
        return;
    }
    FFCapWindow* capWindow = static_cast<FFCapWindow*>(this->parentWidget());
    if(!capWindow || capWindow->getMaxSizeFlag() || window()->isMaximized()){
        QWidget::mouseMoveEvent(event);
        return;
    }
    if (event->buttons() & Qt::LeftButton) {
        FFCapWindow* parentWidget = capWindow;
        if (resizeDir == NODIR && !parentWidget->getMaxSizeFlag()) {
            this->parentWidget()->move(event->globalPos() - dragPos); // 移动窗口
        }
        else {
            QPoint delta = event->globalPos() - (dragPos + initialGeometry.topLeft());
            // 计算鼠标相对于窗口初始位置的偏移
            QRect newGeometry = initialGeometry;
            switch (resizeDir) {
            case TOP:
                newGeometry.setTop(newGeometry.top() + delta.y());
                break;
            case LEFT:
                newGeometry.setLeft(newGeometry.left() + delta.x());
                break;
            case RIGHT:
                newGeometry.setRight(newGeometry.right() + delta.x());
                break;
            case TOP_LEFT:
                newGeometry.setLeft(newGeometry.left() + delta.x());
                newGeometry.setTop(newGeometry.top() + delta.y());
                break;
            case TOP_RIGHT:
                newGeometry.setRight(newGeometry.right() + delta.x());
                newGeometry.setTop(newGeometry.top() + delta.y());
                break;
            default:
                break;
            }
            bool canResize = true;
            QWidget* parentWidget = this->parentWidget();
            if (resizeDir == TOP && newGeometry.height() < parentWidget->minimumHeight()) {
                newGeometry.setTop(initialGeometry.top() + initialGeometry.height() - parentWidget->minimumHeight());
                canResize = false;
            }
            else if ((resizeDir == LEFT || resizeDir == RIGHT) && newGeometry.width() < parentWidget->minimumWidth()) {
                if (resizeDir == LEFT) {
                    newGeometry.setLeft(initialGeometry.right() - parentWidget->minimumWidth());
                }
                else {
                    newGeometry.setRight(initialGeometry.left() + parentWidget->minimumWidth());
                }
                canResize = false;
            }
            // 添加左上角缩放最小尺寸判断
            else if (resizeDir == TOP_LEFT) {
                if (newGeometry.width() < parentWidget->minimumWidth()) {
                    newGeometry.setLeft(initialGeometry.right() - parentWidget->minimumWidth());
                    canResize = false;
                }
                if (newGeometry.height() < parentWidget->minimumHeight()) {
                    newGeometry.setTop(initialGeometry.bottom() - parentWidget->minimumHeight());
                    canResize = false;
                }
            }
            // 添加右上角缩放最小尺寸判断
            else if (resizeDir == TOP_RIGHT) {
                if (newGeometry.width() < parentWidget->minimumWidth()) {
                    newGeometry.setRight(initialGeometry.left() + parentWidget->minimumWidth());
                    canResize = false;
                }
                if (newGeometry.height() < parentWidget->minimumHeight()) {
                    newGeometry.setTop(initialGeometry.bottom() - parentWidget->minimumHeight());
                    canResize = false;
                }
            }

            if (canResize) {
                parentWidget->setGeometry(newGeometry);
            }
        }
    }
    else {
        int dir= getResizeDirction(event->pos());
        switch (dir) {
        case TOP:
            setCursor(Qt::SizeVerCursor);
            break;
        case LEFT:
            setCursor(Qt::SizeHorCursor);
            break;
        case RIGHT:
            setCursor(Qt::SizeHorCursor);
            break;
        case TOP_LEFT:
            setCursor(Qt::SizeFDiagCursor);
            break;
        case TOP_RIGHT:
            setCursor(Qt::SizeBDiagCursor);
            break;
        default:
            setCursor(Qt::ArrowCursor);
            break;
        }
        QWidget::mouseMoveEvent(event);
    }
}

void FFCapHeaderWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        systemOperating = false;
        resizeDir = NODIR;
        setCursor(Qt::ArrowCursor);
    }
}

void FFCapHeaderWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    if(event->button() == Qt::LeftButton && event->pos().x() > BORDER_WIDTH && event->pos().x() < width() - BORDER_WIDTH){
        if(auto* capWindow = qobject_cast<FFCapWindow*>(this->parentWidget())){
            capWindow->toggleMaximize();
        }
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

int FFCapHeaderWidget::getResizeDirction(const QPoint &pos)
{
    enum ResizeDir ret = NODIR;
    if (pos.x() < BORDER_WIDTH) {
        ret = LEFT;
    }
    else if (pos.x() > width() - BORDER_WIDTH) {
        ret = RIGHT;
    }
    else if (pos.y() < BORDER_WIDTH) {
        ret = TOP;
    }

    if(pos.x() < BORDER_WIDTH && pos.y() < BORDER_WIDTH){
        ret = TOP_LEFT;
    }

    else if(pos.x() > width() - BORDER_WIDTH && pos.y() < BORDER_WIDTH){
        ret = TOP_RIGHT;
    }
    return ret;
}
