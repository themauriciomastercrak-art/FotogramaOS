#include "mainwindow.h"
#include "ai/runtime.h"
#include "winshell.h"
#include <QApplication>
extern "C" {
#include <libavutil/log.h>
}
int main(int argc, char** argv) {
    winshell::setAppId();
    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication app(argc, argv);
    QApplication::setApplicationName("Fotograma");
    QApplication::setOrganizationName("Fotograma");
    QApplication::setApplicationVersion("0.3.0");
    fg::ai::setMotorDir(!qEnvironmentVariableIsEmpty("FG_MOTOR") ? qgetenv("FG_MOTOR").toStdString()
                                                              : u8(QApplication::applicationDirPath() + "/motor"));
    av_log_set_level(AV_LOG_ERROR);
    QIcon ic(":/icono.png");
    ic.addFile(":/icono-32.png", {32, 32});
    ic.addFile(":/icono-32.png", {16, 16});
    QApplication::setWindowIcon(ic);
    theme::apply();
    MainWindow w;
    QStringList a = app.arguments().mid(1), files;
    QString smoke;
    for (int i = 0; i < a.size(); ++i)
        if (a[i] == "--smoke" && i + 1 < a.size())
            smoke = a[++i];
        else
            files << a[i];
    winshell::darkTitleBar(&w);
    w.show();
    w.openFiles(files);
    if (!smoke.isEmpty()) w.smokeTest(smoke);
    return app.exec();
}
