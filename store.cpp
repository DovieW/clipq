#include "store.h"
#include <stdexcept>

QString risk(const QString& s, bool audit) {
    static const QRegularExpression credentials(
        R"((?:password|passwd|pwd|api[_ -]?key|access[_ -]?token|auth[_ -]?token|client[_ -]?secret|secret|authorization|cookie|token)["'\s]*[:=]\s*["']?\S+|\bbearer\s+\S+|://[^\s/:]+:[^\s/]+@|-----BEGIN [^-]*PRIVATE KEY-----|otpauth://)",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression keys(
        R"((?:gh[pousr]_|github_pat_|sk-(?:proj-)?|xox[baprs]-|AIza|AKIA|ASIA|glpat-|rk_live_|sk_live_)[a-zA-Z0-9_-]{12,}|eyJ[\w-]{6,}\.[\w-]+\.[\w-]+)");
    static const QRegularExpression digits(R"(^\s*(?:\d[ -]?){6,8}\s*$|\b(?:\d[ -]?){13,19}\b)");
    static const QRegularExpression mixed(
        R"(^\s*(?=\S*[a-z])(?=\S*[A-Z])(?=\S*\d)(?=\S*[^a-zA-Z0-9\s])\S{10,128}\s*$)");
    static const QRegularExpression token(R"(\b[A-Za-z0-9_+/=-]{24,}\b)");
    static const QRegularExpression review(
        R"(\b(?:pin|login|otp|code|passphrase|credential|secret|password|token|key|recovery)\b|\b\d{4,}\b|[^\s@]{1,80}@\S+|\b\w{16,}\b)",
        QRegularExpression::CaseInsensitiveOption);
    if (credentials.match(s).hasMatch() || keys.match(s).hasMatch())
        return "Credential";
    if (digits.match(s).hasMatch())
        return "Possible code or card";
    if (mixed.match(s).hasMatch() && !s.trimmed().startsWith("http"))
        return "Possible password";
    auto matches = token.globalMatch(s);
    while (matches.hasNext()) {
        auto t = matches.next().captured();
        if (!t.contains("/") && t.contains(QRegularExpression("[0-9]")) &&
            t.contains(QRegularExpression("[a-zA-Z]")))
            return "Possible token";
    }
    if (audit && review.match(s).hasMatch())
        return reviewSuggestion;
    return {};
}
bool blocked(const QStringList& formats) {
    for (auto& f : formats)
        if ((protectSecrets &&
             (f.contains("password", Qt::CaseInsensitive) || f.contains("secret", Qt::CaseInsensitive) ||
              f.contains("sensitive", Qt::CaseInsensitive) ||
              f.contains("exclude", Qt::CaseInsensitive) || f == "x-kde-passwordManagerHint")) ||
            f == "application/x-clipq-origin" || f == "application/x-clipq-transient")
            return true;
    return false;
}
QString chooseFormat(const QStringList& formats) {
    if (blocked(formats))
        return {};
    for (QString f : {"image/png", "image/jpeg", "image/webp", "image/bmp", "image/gif", "text/uri-list",
                      "text/plain;charset=utf-8", "text/plain", "text/html", "UTF8_STRING"})
        for (const auto& format : formats)
            if (!format.compare(f, Qt::CaseInsensitive))
                return format;
    return {};
}

QSqlQuery Store::run(QString sql, QVariantList values) {
    QSqlQuery q(db);
    if (!q.prepare(sql))
        throw std::runtime_error("Database schema error");
    for (auto& v : values)
        q.addBindValue(v);
    if (!q.exec())
        throw std::runtime_error("Database operation failed");
    return q;
}
Store::Store(QString path) {
    db = QSqlDatabase::addDatabase("QSQLITE");
    db.setDatabaseName(path);
    if (!db.open())
        throw std::runtime_error("Cannot open local database");
    run("PRAGMA secure_delete=ON");
    run("PRAGMA foreign_keys=ON");
    run("PRAGMA temp_store=MEMORY");
    run("CREATE TABLE IF NOT EXISTS items(id INTEGER PRIMARY KEY AUTOINCREMENT, kind TEXT, body TEXT, "
        "mime TEXT, payload BLOB, thumb BLOB, bytes INTEGER, created INTEGER, reason TEXT)");
    if (!db.record("items").contains("pinned"))
        run("ALTER TABLE items ADD COLUMN pinned INTEGER NOT NULL DEFAULT 0");
    run("CREATE INDEX IF NOT EXISTS by_pin ON items(pinned,id)");
    run("CREATE INDEX IF NOT EXISTS by_pin_size ON items(pinned,bytes,id)");
    run("CREATE TABLE IF NOT EXISTS tags(item INTEGER REFERENCES items(id) ON DELETE CASCADE,tag TEXT "
        "NOT NULL COLLATE NOCASE, PRIMARY KEY(item,tag))");
    run("CREATE INDEX IF NOT EXISTS by_tag ON tags(tag,item)");
    run("CREATE INDEX IF NOT EXISTS by_kind ON items(kind,id)");
    run("CREATE INDEX IF NOT EXISTS by_size ON items(bytes,id)");
    run("CREATE INDEX IF NOT EXISTS for_review ON items(id) WHERE length(reason)>0");
    // Earlier versions scanned the generated dimensions as text, so a four-digit
    // width or height was mistaken for a possible PIN. Preserve all image data.
    run("UPDATE items SET reason=NULL WHERE kind='Image' AND length(reason)>0 AND reason=?",
        {reviewSuggestion});
    run("CREATE VIRTUAL TABLE IF NOT EXISTS search USING "
        "fts5(body,content='items',content_rowid='id',tokenize='trigram')");
    run("INSERT INTO search(search,rank) VALUES('secure-delete',1)");
    run("CREATE TRIGGER IF NOT EXISTS added AFTER INSERT ON items BEGIN INSERT INTO search(rowid,body) "
        "VALUES(new.id,new.body); END");
    run("CREATE TRIGGER IF NOT EXISTS removed AFTER DELETE ON items BEGIN INSERT INTO "
        "search(search,rowid,body) VALUES('delete',old.id,old.body); END");
}
Store::~Store() {
    db.close();
    db = {};
    QSqlDatabase::removeDatabase(QSqlDatabase::defaultConnection);
}
bool Store::add(QString mime, QByteArray data) {
    if (data.isEmpty() || blocked({mime}))
        return false;
    if (mime == "UTF8_STRING")
        mime = "text/plain;charset=utf-8";
    mime = mime.toLower();
    QString type = "Text", body;
    QByteArray thumb;
    if (mime.startsWith("image/")) {
        auto im = QImage::fromData(data, mime.mid(6).toLatin1().constData());
        if (im.isNull())
            return false;
        type = "Image";
        body = QString("%1  ·  %2 × %3").arg(mime.mid(6).toUpper()).arg(im.width()).arg(im.height());
        QBuffer buffer(&thumb);
        buffer.open(QIODevice::WriteOnly);
        im.scaled(160, 120, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(&buffer, "PNG");
    } else {
        body = QString::fromUtf8(data);
        if (body.contains(QChar::Null) || (protectSecrets && !risk(body).isEmpty()))
            return false;
        if (mime == "text/uri-list")
            type = body.startsWith("file:") ? "Files" : "Link";
        else if (mime == "text/html") {
            type = "HTML";
            body = QTextDocumentFragment::fromHtml(body).toPlainText();
            if ((protectSecrets && !risk(body).isEmpty()))
                return false;
        } else if (body.trimmed().contains(QRegularExpression("^https?://")))
            type = "Link";
    }
    auto last = run("SELECT mime,bytes,id FROM items ORDER BY id DESC LIMIT 1");
    if (last.next() && last.value(0) == mime && last.value(1).toLongLong() == data.size() &&
        get(last.value(2).toLongLong()).data == data)
        return false;
    last.finish();
    run("INSERT INTO items(kind,body,mime,payload,thumb,bytes,created,reason) VALUES(?,?,?,?,?,?,?,?)",
        {type, body, mime, data, thumb, data.size(), QDateTime::currentMSecsSinceEpoch(),
         !protectSecrets || type == "Image" ? QString() : risk(body, true)});
    return true;
}
QList<Clip> Store::find(QString term, QString type, bool audit, bool largest, int offset, QString tag,
                        bool pinnedOnly) {
    QString sql =
        "SELECT id,kind,substr(body,1,220),mime,thumb,bytes,created,reason,pinned FROM items WHERE 1";
    QVariantList args;
    if (!term.isEmpty()) {
        if (term.toUcs4().size() >= 3) {
            sql += " AND id IN (SELECT rowid FROM search WHERE search MATCH ?)";
            args << ("\"" + term.replace("\"", "\"\"") + "\"");
        } else {
            sql += " AND instr(lower(body),lower(?))>0";
            args << term;
        }
    }
    if (!type.isEmpty()) {
        sql += " AND kind=?";
        args << type;
    }
    if (audit)
        sql += " AND length(reason)>0";
    if (pinnedOnly)
        sql += " AND pinned=1";
    if (!tag.isEmpty()) {
        sql += " AND id IN (SELECT item FROM tags WHERE tag=?)";
        args << tag;
    }
    sql += largest ? " ORDER BY pinned DESC,bytes DESC,id DESC" : " ORDER BY pinned DESC,id DESC";
    auto q = run(sql + " LIMIT 100 OFFSET ?", args << offset);
    QList<Clip> list;
    while (q.next())
        list.append(Clip{q.value(0).toLongLong(),
                         q.value(1).toString(),
                         q.value(2).toString(),
                         q.value(3).toString(),
                         q.value(7).toString(),
                         {},
                         q.value(4).toByteArray(),
                         q.value(5).toLongLong(),
                         q.value(6).toLongLong(),
                         q.value(8).toBool(),
                         {}});
    return list;
}
Clip Store::get(qint64 id) {
    auto q = run("SELECT kind,body,mime,reason,payload,bytes,created,pinned FROM items WHERE id=?", {id});
    if (!q.next())
        return {};
    return {id,
            q.value(0).toString(),
            q.value(1).toString(),
            q.value(2).toString(),
            q.value(3).toString(),
            q.value(4).toByteArray(),
            {},
            q.value(5).toLongLong(),
            q.value(6).toLongLong(),
            q.value(7).toBool(),
            tags(id)};
}
void Store::pin(qint64 id, bool value) {
    run("UPDATE items SET pinned=? WHERE id=?", {int(value), id});
}
QStringList Store::tags(qint64 id) {
    auto q = id ? run("SELECT tag FROM tags WHERE item=? ORDER BY tag", {id})
                : run("SELECT DISTINCT tag FROM tags ORDER BY tag");
    QStringList result;
    while (q.next())
        result << q.value(0).toString();
    return result;
}
void Store::setTags(qint64 id, QStringList tags) {
    run("BEGIN");
    try {
        run("DELETE FROM tags WHERE item=?", {id});
        for (auto tag : tags) {
            tag = tag.simplified();
            if (!tag.isEmpty())
                run("INSERT OR IGNORE INTO tags(item,tag) VALUES(?,?)", {id, tag});
        }
        run("COMMIT");
    } catch (...) {
        run("ROLLBACK");
        throw;
    }
}
void Store::remove(const QList<qint64>& ids) {
    run("BEGIN");
    try {
        for (auto id : ids)
            run("DELETE FROM items WHERE id=?", {id});
        run("COMMIT");
    } catch (...) {
        run("ROLLBACK");
        throw;
    }
}
void Store::scan() {
    run("BEGIN");
    try {
        auto q = run("SELECT id,body,reason FROM items WHERE kind!='Image'");
        while (q.next()) {
            auto r = risk(q.value(1).toString(), true);
            if (r != q.value(2).toString())
                run("UPDATE items SET reason=? WHERE id=?", {r, q.value(0)});
        }
        q.finish();
        run("COMMIT");
    } catch (...) {
        run("ROLLBACK");
        throw;
    }
}
int Store::count() {
    auto q = run("SELECT count(*) FROM items");
    q.next();
    return q.value(0).toInt();
}

int Store::dataVersion() {
    auto q = run("PRAGMA data_version");
    q.next();
    return q.value(0).toInt();
}
