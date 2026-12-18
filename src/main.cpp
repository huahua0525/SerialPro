#include "ui/window.h"
#include <QApplication>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    app.setApplicationName("SerialPro");
    Window window;
    window.show();
    return app.exec();
}
