#pragma once
#include <QDateTime>

inline QString previewTime(qint64 milliseconds) {
    if (!milliseconds)
        return QStringLiteral("CopyQ import");
    const auto time = QDateTime::fromMSecsSinceEpoch(milliseconds);
    return time.toString(time.date() == QDate::currentDate() ? "h:mm AP" : "MMM d, yyyy  h:mm AP");
}
