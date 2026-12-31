#include "dictations.h"
#include "display_time.h"
#include "store.h"
#include "wayland.h"
#include <QLocalServer>
#include <QLocalSocket>
#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

QString sizeLabel(qint64 bytes) {
    return QLocale().formattedDataSize(bytes, 1);
}
class Preview : public QLabel {
    QPixmap original;

  public:
    Preview() {
        setAlignment(Qt::AlignCenter);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    }
    void setImage(QPixmap p) {
        original = p;
        fit();
    }
    void fit() { setPixmap(original.scaled(size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)); }
    void resizeEvent(QResizeEvent*) override {
        if (!original.isNull())
            fit();
    }
};

// Qt reports available desktop geometry in device-independent pixels.
static QSize pickerSize(QSize available, int clips) {
    int width = qBound(600, qRound(available.width() * 0.39), 720);
    int height = qBound(330, qRound(available.height() * 0.41), 420);
    return QSize(width, clips <= 2 ? 320 : height).boundedTo(available);
}

class Window : public QWidget {
  public:
    Store& store;
    QLineEdit search;
    QComboBox filter, order;
    QListWidget list;
    QStackedWidget pane;
    Preview image;
    QPlainTextEdit text;
    QLabel meta, summary, status, empty;
    QPushButton review{"Review secrets"}, pause{"Pause"}, copy{"Copy"}, erase{"Delete"},
        more{"Load more"}, reveal{"Reveal"}, rescan{"Rescan"};
    QSlider slider{Qt::Horizontal};
    QTimer timer;
    QSettings prefs;
    QSystemTrayIcon tray;
    QMenu menu;
    bool paused = false, working = false;
    Clip current;
    explicit Window(Store& s, bool test = false) : store(s) {
        setWindowTitle("clipq");
        setMinimumSize(560, 300);
        resize(pickerSize(screen()->availableSize(), s.count()));
        auto base = new QVBoxLayout(this);
        base->setContentsMargins(12, 10, 12, 10);
        base->setSpacing(8);
        auto top = new QHBoxLayout;
        auto brand =
            new QLabel("<span style='font-size:21px;font-weight:700;color:#75e3ca'>clipq</span>");
        top->addWidget(brand);
        top->addSpacing(4);
        top->addWidget(&status);
        top->addStretch();
        auto kol = QStandardPaths::findExecutable(
            "kol", {QDir::homePath() + "/.local/bin", "/usr/local/bin", "/usr/bin"});
        if (!kol.isEmpty()) {
            auto button = new QPushButton("Dictations");
            top->addWidget(button);
            connect(button, &QPushButton::clicked, this, [this, kol] { Dictations(this, kol).exec(); });
        }
        top->addWidget(&pause);
        top->addWidget(&review);
        top->addWidget(&rescan);
        base->addLayout(top);
        auto tools = new QHBoxLayout;
        search.setPlaceholderText("Search history    Ctrl+F");
        search.setClearButtonEnabled(true);
        filter.addItems({"All types", "Text", "Image", "Link", "Files", "HTML"});
        filter.setAccessibleName("Filter by type");
        order.addItems({"Newest first", "Largest first"});
        order.setAccessibleName("Sort history");
        tools->addWidget(&search, 1);
        tools->addWidget(&filter);
        tools->addWidget(&order);
        base->addLayout(tools);
        auto split = new QSplitter;
        split->setHandleWidth(8);
        list.setSelectionMode(QAbstractItemView::ExtendedSelection);
        list.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list.setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list.setAccessibleName("History");
        split->addWidget(&list);
        auto side = new QFrame;
        side->setObjectName("side");
        auto layout = new QVBoxLayout(side);
        layout->setContentsMargins(10, 10, 10, 10);
        meta.setWordWrap(true);
        layout->addWidget(&meta);
        layout->addWidget(&pane, 1);
        pane.addWidget(&empty);
        pane.addWidget(&image);
        pane.addWidget(&text);
        empty.setAlignment(Qt::AlignCenter);
        empty.setWordWrap(true);
        text.setReadOnly(true);
        auto actions = new QHBoxLayout;
        actions->addWidget(&erase);
        actions->addStretch();
        actions->addWidget(&reveal);
        actions->addWidget(&copy);
        layout->addLayout(actions);
        split->addWidget(side);
        split->setSizes({300, 360});
        split->setChildrenCollapsible(false);
        base->addWidget(split, 1);
        auto foot = new QHBoxLayout;
        foot->addWidget(&summary);
        foot->addWidget(&more);
        foot->addStretch();
        foot->addWidget(new QLabel("Row size"));
        slider.setRange(32, 144);
        slider.setValue(test ? 46 : prefs.value("rowSize", 46).toInt());
        slider.setAccessibleName("History row size");
        slider.setFixedWidth(98);
        foot->addWidget(&slider);
        base->addLayout(foot);
        review.setCheckable(true);
        rescan.hide();
        copy.setObjectName("copy");
        erase.setObjectName("erase");
        setStyleSheet(R"(
        QWidget{background:#13171f;color:#e7edf5;font:14px "Noto Sans";}
        QLabel{background:transparent;color:#aebed0}
        QLineEdit,QComboBox,QPushButton{background:#212937;border:1px solid #354054;border-radius:7px;padding:5px 8px}
        QLineEdit{font-size:15px;padding:6px 8px;background:#1b222e}
        QLineEdit:focus,QPushButton:focus,QComboBox:focus{border-color:#75e3ca}
        QPushButton:hover{background:#324255}
        QPushButton:checked,QPushButton#copy{background:#75e3ca;color:#112925;font-weight:bold}
        QPushButton#erase{color:#ffaaa5}
        QPushButton:disabled,QPushButton#copy:disabled,QPushButton#erase:disabled{color:#8794a4;background:#202632}
        QListWidget,QFrame#side{border:1px solid #2e3949;border-radius:10px;background:#1a202b}
        QListWidget::item{padding:0 8px;border-bottom:1px solid #2a3443}
        QListWidget::item:selected{background:#234540;color:#dcfff5;border-left:3px solid #75e3ca}
        QStackedWidget,QPlainTextEdit{background:#1a202b;border:none;font-size:16px}
        QSplitter::handle{width:8px}
        QSlider::groove:horizontal{background:#39485c;height:4px}
        QSlider::handle:horizontal{background:#75e3ca;width:14px;margin:-5px 0;border-radius:7px}
        )");
        timer.setSingleShot(true);
        timer.setInterval(120);
        connect(&search, &QLineEdit::textChanged, this, [this] {
            timer.start();
            copy.setEnabled(false);
            erase.setEnabled(false);
        });
        connect(&timer, &QTimer::timeout, this, [this] { refresh(); });
        connect(&filter, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
        connect(&order, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
        connect(&slider, &QSlider::valueChanged, this, [this, test](int v) {
            if (!test)
                prefs.setValue("rowSize", v);
            sizeRows();
        });
        connect(&more, &QPushButton::clicked, this, [this] { refresh(true); });
        connect(&review, &QPushButton::toggled, this, [this](bool on) {
            rescan.setVisible(on);
            review.setText(on ? "Back to history" : "Review secrets");
            search.clear();
            filter.setCurrentIndex(0);
            refresh();
        });
        connect(&rescan, &QPushButton::clicked, this, [this] {
            store.scan();
            refresh();
        });
        connect(&list, &QListWidget::itemSelectionChanged, this, [this] { preview(); });
        connect(&list, &QListWidget::itemDoubleClicked, this, [this] { copy.click(); });
        connect(&reveal, &QPushButton::clicked, this, [this] { preview(true); });
        connect(&copy, &QPushButton::clicked, this, [this] { copyCurrent(); });
        connect(&erase, &QPushButton::clicked, this, [this] {
            QList<qint64> ids;
            for (auto row : list.selectedItems())
                ids << row->data(Qt::UserRole).toLongLong();
            if (!ids.empty() &&
                QMessageBox::question(
                    this, "Delete permanently",
                    QString("Delete %1 selected clips from clipq? This cannot be undone. Other apps and "
                            "the system clipboard keep their copies.")
                        .arg(ids.size()),
                    QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes) {
                store.remove(ids);
                refresh();
            }
        });
        connect(&pause, &QPushButton::clicked, this, [this] {
            paused = !paused;
            pause.setText(paused ? "Resume" : "Pause");
            updateStatus();
        });
        auto key = [this](QKeySequence k, auto fn) {
            connect(new QShortcut(k, this), &QShortcut::activated, this, fn);
        };
        key(QKeySequence::Find, [this] {
            search.setFocus();
            search.selectAll();
        });
        key(Qt::Key_Escape, [this] {
            if (search.text().isEmpty())
                close();
            else
                search.clear();
        });
        key(Qt::Key_Return, [this] { copy.click(); });
        key(Qt::Key_Enter, [this] { copy.click(); });
        auto del = new QShortcut(QKeySequence::Delete, &list);
        del->setContext(Qt::WidgetShortcut);
        connect(del, &QShortcut::activated, &erase, &QPushButton::click);
        search.installEventFilter(this);
        if (!test && (QSystemTrayIcon::isSystemTrayAvailable() ||
                      QCoreApplication::arguments().contains("--background"))) {
            tray.setIcon(
                QIcon::fromTheme("edit-paste", style()->standardIcon(QStyle::SP_FileDialogListView)));
            tray.setToolTip("clipq");
            menu.addAction("Open clipq", this, [this] { open(); });
            menu.addAction("Pause or resume", &pause, &QPushButton::click);
            menu.addAction("Quit clipq", qApp, &QApplication::quit);
            tray.setContextMenu(&menu);
            connect(&tray, &QSystemTrayIcon::activated, this, [this](auto why) {
                if (why == QSystemTrayIcon::Trigger)
                    open();
            });
            tray.show();
            qApp->setQuitOnLastWindowClosed(false);
        }
        refresh();
        search.setFocus();
    }
    ~Window() override {
        search.removeEventFilter(this);
        tray.setContextMenu(nullptr);
    }
    bool eventFilter(QObject* obj, QEvent* e) override {
        if (obj == &search && e->type() == QEvent::KeyPress && list.count()) {
            int k = static_cast<QKeyEvent*>(e)->key();
            if (k == Qt::Key_Down || k == Qt::Key_Up) {
                list.setCurrentRow(
                    qBound(0, list.currentRow() + (k == Qt::Key_Down ? 1 : -1), list.count() - 1));
                return true;
            }
        }
        return QWidget::eventFilter(obj, e);
    }
    void open() {
        refresh();
        showNormal();
        raise();
        activateWindow();
        search.setFocus();
        search.selectAll();
    }
    void updateStatus() { status.setText(!working ? "Recorder unavailable" : paused ? "Paused" : ""); }
    void sizeRows() {
        int h = slider.value();
        list.setIconSize({h - 12, h - 12});
        for (int i = 0; i < list.count(); i++)
            list.item(i)->setSizeHint({0, h});
    }
    void refresh(bool append = false) {
        QSignalBlocker block(list);
        timer.stop();
        if (!append)
            list.clear();
        auto rows = store.find(search.text(), filter.currentIndex() ? filter.currentText() : QString(),
                               review.isChecked(), order.currentIndex(), list.count());
        for (auto& c : rows) {
            const auto title = c.needsReveal(review.isChecked()) ? QString("Hidden clip")
                               : c.type == "Image"               ? QString()
                                                                 : c.text.simplified();
            auto item = new QListWidgetItem(title, &list);
            if (c.type == "Image")
                item->setData(Qt::AccessibleTextRole, "Image");
            item->setData(Qt::UserRole, c.id);
            if (!c.needsReveal(review.isChecked()) && !c.thumb.isEmpty()) {
                QPixmap pix;
                pix.loadFromData(c.thumb);
                item->setIcon(pix);
            }
        }
        sizeRows();
        more.setVisible(rows.size() == 100);
        summary.setText(QString("%1 shown   ·   %2 saved").arg(list.count()).arg(store.count()));
        if (!append && list.count())
            list.setCurrentRow(0);
        preview();
    }
    void preview(bool showSecret = false) {
        auto selected = list.selectedItems();
        current =
            selected.size() == 1 ? store.get(selected.first()->data(Qt::UserRole).toLongLong()) : Clip{};
        bool hidden = current.id && current.needsReveal(review.isChecked()) && !showSecret;
        erase.setEnabled(!selected.empty());
        reveal.setVisible(hidden);
        copy.setEnabled(current.id && !hidden);
        const auto format = current.type == "Image" ? current.text : current.type;
        meta.setText(current.id
                         ? format + "    " + sizeLabel(current.bytes) + "    " + previewTime(current.time)
                         : "Preview");
        pane.setCurrentWidget(&empty);
        text.clear();
        image.clear();
        if (!current.id) {
            empty.setText(selected.size() > 1 ? QString("%1 selected").arg(selected.size())
                          : review.isChecked()
                              ? "No matching candidates. Secret detection can miss items."
                          : store.count() ? "No matching clips"
                                          : "Copy text, a link or an image to start.");
            return;
        }
        if (hidden) {
            empty.setText(current.reason + "\n\nReveal to inspect this clip privately.");
            return;
        }
        if (current.type == "Image") {
            QPixmap p;
            p.loadFromData(current.data);
            image.setImage(p);
            pane.setCurrentWidget(&image);
        } else {
            text.setPlainText(current.text.left(200000));
            pane.setCurrentWidget(&text);
        }
    }
    void copyCurrent() {
        if (!current.id || !copy.isEnabled() || timer.isActive())
            return;
        auto data = new QMimeData;
        if (current.type == "Image")
            data->setImageData(QImage::fromData(current.data));
        else
            data->setText(current.text);
        data->setData(current.mime, current.data);
        data->setData("application/x-clipq-origin", "1");
        QApplication::clipboard()->setMimeData(data);
        summary.setText("Copied    ·    Paste with Ctrl+V");
        if (tray.isVisible())
            hide();
    }
    void hideEvent(QHideEvent* e) override {
        search.clear();
        preview();
        QWidget::hideEvent(e);
    }
};

int selfTest(QString screenshot) {
    QTemporaryDir tmp;
    if (!tmp.isValid())
        return 1;
    auto file = tmp.filePath("test.sqlite");
#define VERIFY(x)                                                                                        \
    if (!(x)) {                                                                                          \
        qCritical() << "Check failed on line" << __LINE__;                                               \
        return 1;                                                                                        \
    }
    {
        Store s(file);
        VERIFY(chooseFormat({"text/plain", "x-kde-passwordManagerHint"}).isEmpty())
        VERIFY(!s.add("text/plain", "password=sample"))
        VERIFY(!s.add("text/plain", "123456"))
        VERIFY(!s.add("text/plain", "Bearer example"))
        VERIFY(blocked({"text/plain", "application/x-clipq-transient"}))
        VERIFY(s.count() == 0)
        VERIFY(s.add("text/plain", "Bring the spare key upstairs"))
        VERIFY(s.add("text/plain", "A quick brown fox"))
        VERIFY(s.find("uick").size() == 1)
        VERIFY(s.find("FOX").size() == 1)
        VERIFY(s.find("qu").size() == 1)
        VERIFY(s.find("\"test\"").empty())
        QSqlQuery legacy;
        VERIFY(legacy.exec(
            "INSERT INTO items(kind,body,bytes,created) VALUES('Text','password=synthetic',18,1)"))
        s.scan();
        VERIFY(s.find({}, {}, true).size() == 2)
        s.remove({s.find("synthetic").first().id});
        VERIFY(s.find("synthetic").isEmpty())
        VERIFY(s.find({}, {}, true).size() == 1)
        s.remove({s.find("fox").first().id});
        VERIFY(s.find("fox").isEmpty())
        VERIFY(s.add("text/plain", "https://example.org/reading-list"))
        VERIFY(s.add("text/plain", "Review the shared notes after lunch"))
        VERIFY(s.add("text/uri-list", "file:///tmp/sketches.pdf"))
        VERIFY(s.add("text/plain", "Meet at the north entrance"))
        QImage large(2881, 1801, QImage::Format_RGB32);
        large.fill(Qt::cyan);
        QByteArray screen;
        QBuffer screenBuf(&screen);
        screenBuf.open(QIODevice::WriteOnly);
        VERIFY(large.save(&screenBuf, "PNG"))
        VERIFY(s.add("image/png", screen))
        VERIFY(s.find().first().reason.isEmpty())
        VERIFY(s.find({}, "Image", true).isEmpty())
        s.remove({s.find().first().id});
        QImage image(960, 620, QImage::Format_RGB32);
        image.fill(QColor("#244558"));
        QPainter p(&image);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#f8c48f"));
        p.drawEllipse(380, 100, 200, 200);
        p.setBrush(QColor("#50958d"));
        p.drawPolygon(QPolygon{{0, 450}, {320, 210}, {850, 620}, {0, 620}});
        p.setBrush(QColor("#17323a"));
        p.drawPolygon(QPolygon{{0, 620}, {710, 245}, {960, 460}, {960, 620}});
        p.end();
        QByteArray png;
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        image.save(&buf, "PNG");
        VERIFY(s.add("image/png", png))
        VERIFY(s.find({}, "Image").size() == 1)
        VERIFY(s.get(s.find().first().id).data == png)
        VERIFY(pickerSize({1646, 1029}, 1) == QSize(642, 320))
        VERIFY(pickerSize({2648, 1490}, 20) == QSize(720, 420))
        VERIFY(pickerSize({1366, 768}, 10) == QSize(600, 330))
        Window w(s, true);
        w.working = true;
        w.updateStatus();
        w.show();
        qApp->processEvents();
        VERIFY(w.pane.currentWidget() == &w.image)
        VERIFY(w.width() <= 720 && w.height() <= 420)
        VERIFY(w.status.text().isEmpty())
        VERIFY(w.list.item(0)->text().isEmpty() && !w.list.item(0)->icon().isNull())
        VERIFY(w.list.item(1)->text() == "Meet at the north entrance")
        VERIFY(w.meta.text().contains("PNG") && w.meta.text().contains(previewTime(w.current.time)))
        const QDate day(2020, 1, 1);
        VERIFY(previewTime(QDateTime(day, QTime(0, 5)).toMSecsSinceEpoch()).endsWith("12:05 AM"))
        VERIFY(previewTime(QDateTime(day, QTime(12, 0)).toMSecsSinceEpoch()).endsWith("12:00 PM"))
        VERIFY(previewTime(QDateTime(day, QTime(15, 7)).toMSecsSinceEpoch()).endsWith("3:07 PM"))
        w.pause.click();
        VERIFY(w.status.text() == "Paused")
        w.pause.click();
        VERIFY(w.status.text().isEmpty())
        if (!screenshot.isEmpty())
            VERIFY(w.grab().save(screenshot))
        w.list.setCurrentRow(w.list.count() - 1);
        VERIFY(w.list.currentItem()->text() == "Bring the spare key upstairs")
        VERIFY(w.copy.isEnabled() && w.reveal.isHidden())
        VERIFY(w.text.toPlainText() == "Bring the spare key upstairs")
        w.review.click();
        VERIFY(w.list.count() == 1 && !w.copy.isEnabled())
        w.reveal.click();
        VERIFY(w.copy.isEnabled())
        w.review.click();
        w.slider.setValue(100);
        VERIFY(w.list.item(0)->sizeHint().height() == 100)
        w.filter.setCurrentText("Link");
        VERIFY(w.list.count() == 1)
        VERIFY(legacy.exec("UPDATE items SET reason='Review suggested' WHERE kind='Image'"))
    }
    Store reopened(file);
    VERIFY(reopened.count() == 6)
    VERIFY(reopened.find({}, "Image", true).isEmpty())
    VERIFY(!reopened.find({}, "Image").first().thumb.isEmpty())
    VERIFY(reopened.find({}, {}, true).size() == 1)
    Clip credential;
    credential.reason = "Credential";
    VERIFY(credential.needsReveal(false))
    VERIFY(reopened.find("fox").isEmpty())
    if (qEnvironmentVariableIsSet("CLIPQ_STRESS_TEST")) {
        QSqlQuery q;
        VERIFY(q.exec(
            "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<100000) INSERT INTO "
            "items(kind,body,bytes,created) SELECT 'Text','Test sentence number '||i,22,1 FROM n"))
        QElapsedTimer elapsed;
        elapsed.start();
        VERIFY(reopened.find("spare key").size() == 1)
        qInfo() << "100k indexed search, oldest match (ms)" << elapsed.restart();
        VERIFY(reopened.find("missing text").isEmpty())
        qInfo() << "100k indexed search, no match (ms)" << elapsed.elapsed();
        VERIFY(reopened.find("sentence", "Text", false, false, 99900).size() == 100)
    }
    return 0;
}
int main(int argc, char** argv) {
#ifdef Q_OS_UNIX
    umask(0077);
#endif
    if (argc == 2 && QByteArray(argv[1]) == "--version") {
        puts("clipq 0.1.4");
        return 0;
    }
    if (argc == 2 && QByteArray(argv[1]) == "--help") {
        puts("clipq [show | review | --background | status | latest-image | --version | --help]");
        return 0;
    }
    class Application : public QApplication {
      public:
        using QApplication::QApplication;
        bool notify(QObject* obj, QEvent* event) override {
            try {
                return QApplication::notify(obj, event);
            } catch (const std::exception&) {
                qCritical() << "Local operation failed";
                QMessageBox::warning(nullptr, "clipq",
                                     "Could not complete the operation. Check the local database and "
                                     "available disk space.");
                return false;
            }
        }
    };
#ifdef Q_OS_LINUX
    if (qEnvironmentVariableIsSet("WAYLAND_DISPLAY") && !qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "wayland");
#endif
    Application app(argc, argv);
    app.setApplicationName("clipq");
    app.setOrganizationName("clipq");
    app.setApplicationVersion("0.1.4");
    app.setDesktopFileName("clipq");
    try {
        QString action = app.arguments().value(1, "show");
        if (action == "--self-test")
            return selfTest(app.arguments().value(2));
        if (action != "show" && action != "review" && action != "--background" && action != "status" &&
            action != "latest-image")
            return 2;
        QString root = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        if (action == "latest-image") {
            // Explicit local pipe only. Never send clipboard bytes over the activation socket.
            auto db = QSqlDatabase::addDatabase("QSQLITE");
            db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1500");
            db.setDatabaseName(root + "/history.sqlite");
            if (!db.open())
                return 4;
            QSqlQuery q(db);
            if (!q.exec("SELECT payload FROM items WHERE kind='Image' ORDER BY id DESC LIMIT 1") ||
                !q.next())
                return 4;
            auto bytes = q.value(0).toByteArray();
            return fwrite(bytes.constData(), 1, bytes.size(), stdout) == size_t(bytes.size()) &&
                           fflush(stdout) == 0
                       ? 0
                       : 5;
        }
        if (!QDir().mkpath(root))
            throw std::runtime_error("Cannot create local data directory");
        QString name = root + "/control";
        QLockFile lock(root + "/lock");
        if (action == "status" || !lock.tryLock()) {
            if (action == "--background")
                return 0;
            QLocalSocket client;
            client.connectToServer(name);
            if (!client.waitForConnected(1000))
                return 3;
            client.write(action.toUtf8() + "\n");
            if (!client.waitForBytesWritten(1500))
                return 3;
            if (action == "status") {
                if (!client.canReadLine() && !client.waitForReadyRead(1500))
                    return 3;
                auto line = client.readLine();
                if (line.isEmpty())
                    return 3;
                fputs(line.constData(), stdout);
            }
            return 0;
        }
        Store store(root + "/history.sqlite");
        Window w(store);
        QLocalServer ipc;
        ipc.setSocketOptions(QLocalServer::UserAccessOption);
        QLocalServer::removeServer(name);
        if (!ipc.listen(name))
            throw std::runtime_error("Cannot start local control socket");
        QObject::connect(&ipc, &QLocalServer::newConnection, &w, [&] {
            auto sock = ipc.nextPendingConnection();
            sock->setReadBufferSize(32);
            QObject::connect(sock, &QLocalSocket::disconnected, sock, &QObject::deleteLater);
            QObject::connect(sock, &QLocalSocket::readyRead, &w, [&, sock] {
                if (!sock->canReadLine())
                    return;
                auto cmd = sock->readLine().trimmed();
                if (cmd == "status") {
                    QJsonObject status{{"recording", w.working && !w.paused},
                                       {"visible", w.isVisible()},
                                       {"version", app.applicationVersion()}};
                    sock->write(QJsonDocument(status).toJson(QJsonDocument::Compact) + "\n");
                }
                sock->disconnectFromServer();
                if (cmd == "show" || cmd == "review") {
                    w.review.setChecked(cmd == "review");
                    w.open();
                }
            });
        });
        auto receive = [&](QString mime, QByteArray data) {
            if (w.paused)
                return;
            try {
                if (store.add(mime, data)) {
                    if (w.list.selectedItems().size() > 1 || w.review.isChecked() ||
                        w.list.currentRow() > 0)
                        w.summary.setText("New clips saved   ·   Ctrl+R to refresh");
                    else
                        w.refresh();
                }
            } catch (...) {
                w.status.setText("Could not save clip");
            }
        };
        QObject::connect(new QShortcut(QKeySequence::Refresh, &w), &QShortcut::activated, &w,
                         [&] { w.refresh(); });
        QObject::connect(new QShortcut(QKeySequence("Ctrl+R"), &w), &QShortcut::activated, &w,
                         [&] { w.refresh(); });
#ifdef Q_OS_LINUX
        if (app.platformName().startsWith("wayland")) {
            w.working = monitorWayland(&w, receive, [&] { w.status.setText("Capture interrupted"); });
        } else
#endif
        {
            QObject::connect(app.clipboard(), &QClipboard::dataChanged, &w, [&] {
                auto d = app.clipboard()->mimeData();
                if (!d || w.paused)
                    return;
                auto mime = chooseFormat(d->formats());
                if (!mime.isEmpty())
                    receive(mime, d->data(mime));
                else if (!blocked(d->formats()) && d->hasImage()) {
                    QByteArray data;
                    QBuffer b(&data);
                    b.open(QIODevice::WriteOnly);
                    qvariant_cast<QImage>(d->imageData()).save(&b, "PNG");
                    receive("image/png", data);
                }
            });
            w.working = true;
        }
        w.updateStatus();
        w.review.setChecked(action == "review");
        if (action == "--background") {
            app.setQuitOnLastWindowClosed(false);
            if (!w.working)
                return 6;
        } else
            w.open();
        return app.exec();
    } catch (const std::exception& err) {
        qCritical() << err.what();
        return 1;
    }
}
