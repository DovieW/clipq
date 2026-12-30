#pragma once
#include <QtCore>
using Capture = std::function<void(QString, QByteArray)>;
bool monitorWayland(QObject* owner, Capture receive, std::function<void()> failed);
