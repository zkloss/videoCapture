#include "ui/ffcapwindow.h"
#include <QApplication>
#include<QFile>
#include<QIcon>
#include<QFont>
#include"capture/ffcaptureutil.h"


int main(int argc, char *argv[])
{
    QApplication a(argc, argv);

    // 统一使用微软雅黑 UI，字号按 pt 设置（150% 缩放下映射为整数物理像素，小字更清晰）
    QFont appFont(QStringLiteral("Microsoft YaHei UI"));
    appFont.setPointSize(9);
    appFont.setStyleStrategy(QFont::PreferAntialias);
    appFont.setHintingPreference(QFont::PreferFullHinting);
    a.setFont(appFont);

    a.setApplicationName(QStringLiteral("录屏推流平台"));
    QIcon icon(":/image/icon.svg");
    a.setWindowIcon(icon);

    QFile styleFile(QStringLiteral(":/style/app.qss"));
    if(styleFile.open(QIODevice::ReadOnly | QIODevice::Text)){
        a.setStyleSheet(QString::fromUtf8(styleFile.readAll()));
    }

    FFCaptureUtil captureUtil;
    captureUtil.initialize();
    captureUtil.startCapture();

    return a.exec();
}
