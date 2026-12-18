#include "ui/window.h"
#include <QApplication>
#include <QStandardPaths>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    app.setApplicationName("SerialPro");
    Window window(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/logs");
    window.show();
    return app.exec();
}
