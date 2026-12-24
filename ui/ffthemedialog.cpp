#include "ffthemedialog.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QMouseEvent>
#include <QEvent>
#include <QApplication>

FFThemeDialog::FFThemeDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setModal(true);
    setWindowTitle(QStringLiteral("提示"));

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(22, 22, 22, 22);
    rootLayout->setSpacing(0);

    auto* cardFrame = new QFrame(this);
    cardFrame->setObjectName(QStringLiteral("themeDialogCard"));
    cardFrame->setStyleSheet(QStringLiteral(
        "QFrame#themeDialogCard{background:#fffdf8;border:2px solid #2b2118;border-radius:18px;}"
        "QPushButton{min-height:34px;padding:0 16px;border:2px solid #2b2118;border-radius:10px;"
        "background:#fffdf8;color:#2b2118;font-size:10.5pt;font-weight:600;}"
        "QPushButton:hover{background:#efe6d8;}"
        "QPushButton:pressed{background:#e3d5c1;}"
        "QPushButton[primary=\"true\"]{background:#c8431a;color:#fffdf8;}"
        "QPushButton[primary=\"true\"]:hover{background:#d9572b;}"
        "QPushButton#dialogCloseBtn{min-height:26px;max-height:26px;min-width:26px;max-width:26px;"
        "padding:0;border-radius:13px;border:2px solid #2b2118;background:#fffdf8;font-size:11pt;}"));
    card = cardFrame;
    card->installEventFilter(this);
    card->setCursor(Qt::ArrowCursor);

    auto* shadow = new QGraphicsDropShadowEffect(card);
    shadow->setBlurRadius(28);
    shadow->setOffset(0, 8);
    shadow->setColor(QColor(43, 33, 24, 70));
    card->setGraphicsEffect(shadow);
    rootLayout->addWidget(card);

    auto* cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(24, 20, 24, 20);
    cardLayout->setSpacing(14);

    // 顶部标题栏：圆形徽标 + 标题 + 关闭按钮，可按压拖动窗口
    auto* headerWidget = new QWidget(card);
    headerWidget->setObjectName(QStringLiteral("themeDialogHeader"));
    headerWidget->installEventFilter(this);
    header = headerWidget;
    auto* headerLayout = new QHBoxLayout(headerWidget);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->setSpacing(10);

    badgeLabel = new QLabel(QStringLiteral("i"), headerWidget);
    badgeLabel->setAlignment(Qt::AlignCenter);
    badgeLabel->setFixedSize(30, 30);
    badgeLabel->setStyleSheet(QStringLiteral(
        "QLabel{background:#c8431a;color:#fffdf8;border:2px solid #2b2118;border-radius:15px;"
        "font-size:12pt;font-weight:700;}"));
    headerLayout->addWidget(badgeLabel);

    titleLabel = new QLabel(QStringLiteral("提示"), headerWidget);
    titleLabel->setStyleSheet(QStringLiteral("QLabel{color:#2b2118;font-size:13pt;font-weight:700;}"));
    headerLayout->addWidget(titleLabel);

    headerLayout->addStretch(1);

    auto* closeBtn = new QPushButton(QStringLiteral("×"), headerWidget);
    closeBtn->setObjectName(QStringLiteral("dialogCloseBtn"));
    closeBtn->setCursor(Qt::PointingHandCursor);
    closeBtn->setToolTip(QStringLiteral("关闭"));
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);
    headerLayout->addWidget(closeBtn);

    cardLayout->addWidget(headerWidget);

    bodyLayout = new QVBoxLayout();
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(10);
    cardLayout->addLayout(bodyLayout);

    statusLabel = new QLabel(card);
    statusLabel->setStyleSheet(QStringLiteral("QLabel{color:#7d7265;font-size:9.5pt;}"));
    statusLabel->setWordWrap(true);
    cardLayout->addWidget(statusLabel);

    footerLayout = new QHBoxLayout();
    footerLayout->setContentsMargins(0, 4, 0, 0);
    footerLayout->setSpacing(8);
    footerLayout->addStretch(1);
    cardLayout->addLayout(footerLayout);
}

void FFThemeDialog::setDialogTitle(const QString& title, const QString& badgeText)
{
    titleLabel->setText(title);
    badgeLabel->setText(badgeText.isEmpty() ? QStringLiteral("i") : badgeText);
    setWindowTitle(title);
}

QLabel* FFThemeDialog::addMessage(const QString& text, bool selectable)
{
    auto* label = new QLabel(text, card);
    label->setWordWrap(true);
    label->setStyleSheet(QStringLiteral("QLabel{color:#2b2118;font-size:10.5pt;line-height:150%;}"));
    if(selectable){
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        label->setCursor(Qt::IBeamCursor);
    }
    bodyLayout->addWidget(label);
    return label;
}

QLabel* FFThemeDialog::addCaption(const QString& text)
{
    auto* label = new QLabel(text, card);
    label->setWordWrap(true);
    label->setStyleSheet(QStringLiteral("QLabel{color:#7d7265;font-size:9.5pt;}"));
    bodyLayout->addWidget(label);
    return label;
}

QPushButton* FFThemeDialog::addButton(const QString& text, bool primary)
{
    auto* btn = new QPushButton(text, card);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setProperty("primary", primary);
    footerLayout->addWidget(btn);
    return btn;
}

void FFThemeDialog::setStatusText(const QString& text, bool success)
{
    statusLabel->setText(text);
    statusLabel->setStyleSheet(success
        ? QStringLiteral("QLabel{color:#c8431a;font-size:9.5pt;font-weight:600;}")
        : QStringLiteral("QLabel{color:#7d7265;font-size:9.5pt;}"));
}

void FFThemeDialog::showWarning(QWidget* parent, const QString& title, const QString& text)
{
    FFThemeDialog dlg(parent);
    dlg.setDialogTitle(title, QStringLiteral("!"));
    dlg.badgeLabel->setStyleSheet(QStringLiteral(
        "QLabel{background:#c8431a;color:#fffdf8;border:2px solid #2b2118;border-radius:15px;"
        "font-size:12pt;font-weight:700;}"));
    dlg.addMessage(text, true);
    dlg.setStatusText(QString());
    auto* ok = dlg.addButton(QStringLiteral("知道了"), true);
    ok->setDefault(true);
    connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
    dlg.exec();
}

void FFThemeDialog::showInfo(QWidget* parent, const QString& title, const QString& text)
{
    FFThemeDialog dlg(parent);
    dlg.setDialogTitle(title, QStringLiteral("i"));
    dlg.addMessage(text, true);
    dlg.setStatusText(QString());
    auto* ok = dlg.addButton(QStringLiteral("知道了"), true);
    ok->setDefault(true);
    connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
    dlg.exec();
}

bool FFThemeDialog::eventFilter(QObject* watched, QEvent* event)
{
    if(watched == card || watched == header){
        if(event->type() == QEvent::MouseButtonPress){
            auto* me = static_cast<QMouseEvent*>(event);
            if(me->button() == Qt::LeftButton){
                dragging = true;
                dragOffset = me->globalPosition().toPoint() - frameGeometry().topLeft();
                return true;
            }
        }
        else if(event->type() == QEvent::MouseMove && dragging){
            auto* me = static_cast<QMouseEvent*>(event);
            if(me->buttons() & Qt::LeftButton){
                move(me->globalPosition().toPoint() - dragOffset);
                return true;
            }
        }
        else if(event->type() == QEvent::MouseButtonRelease){
            dragging = false;
        }
    }
    return QDialog::eventFilter(watched, event);
}
