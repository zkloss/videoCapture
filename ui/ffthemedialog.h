#ifndef FFTHEMEDIALOG_H
#define FFTHEMEDIALOG_H

#include <QDialog>
#include <QPoint>

class QLabel;
class QVBoxLayout;
class QHBoxLayout;
class QPushButton;

// 与主界面一致的暖纸风格弹窗，替代系统默认 QMessageBox
class FFThemeDialog : public QDialog
{
    Q_OBJECT
public:
    explicit FFThemeDialog(QWidget* parent = nullptr);

    void setDialogTitle(const QString& title, const QString& badgeText = QStringLiteral("i"));
    QVBoxLayout* contentLayout() const { return bodyLayout; }
    QLabel* addMessage(const QString& text, bool selectable = false);
    QLabel* addCaption(const QString& text);
    QPushButton* addButton(const QString& text, bool primary = false);
    void setStatusText(const QString& text, bool success = false);

    static void showWarning(QWidget* parent, const QString& title, const QString& text);
    static void showInfo(QWidget* parent, const QString& title, const QString& text);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QWidget* card = nullptr;
    QWidget* header = nullptr;
    QLabel* titleLabel = nullptr;
    QLabel* badgeLabel = nullptr;
    QLabel* statusLabel = nullptr;
    QVBoxLayout* bodyLayout = nullptr;
    QHBoxLayout* footerLayout = nullptr;
    QPoint dragOffset;
    bool dragging = false;
};

#endif // FFTHEMEDIALOG_H
