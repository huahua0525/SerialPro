#pragma once
#include <QIcon>
#include <QString>

namespace Theme {
enum Symbol { Pulse, Port, Route, Frame, Folder, Power, Send, Clear, Terminal, Arrow, Pause, Play };
QIcon icon(Symbol symbol, QString color = "#82e3c2");
QString stylesheet();
}
