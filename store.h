#pragma once
#include <QtSql>
#include <QtWidgets>

inline bool protectSecrets = false;
inline const QString reviewSuggestion = QStringLiteral("Review suggested");

struct Clip {
    qint64 id = 0;
    QString type, text, mime, reason;
    QByteArray data, thumb;
    qint64 bytes = 0, time = 0;

    bool pinned = false;
    QStringList tags;
    bool needsReveal(bool reviewing) const {
        return protectSecrets && !reason.isEmpty() && (reviewing || reason != reviewSuggestion);
    }
};
QString risk(const QString& text, bool audit = false);
bool blocked(const QStringList& formats);
QString chooseFormat(const QStringList& formats);
class Store {
    QSqlDatabase db;
    QSqlQuery run(QString sql, QVariantList values = {});

  public:
    explicit Store(QString path);
    ~Store();
    bool add(QString mime, QByteArray data);
    QList<Clip> find(QString term = {}, QString type = {}, bool audit = false, bool largest = false,
                     int offset = 0, QString tag = {}, bool pinnedOnly = false);
    void pin(qint64 id, bool value);
    void setTags(qint64 id, QStringList tags);
    QStringList tags(qint64 id = 0);
    Clip get(qint64 id);
    void remove(const QList<qint64>& ids);
    void scan();
    int count();
    int dataVersion();
};
