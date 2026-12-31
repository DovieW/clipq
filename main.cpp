#include "dictations.h"
#include "display_time.h"
#include "paste.h"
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
static QSize pickerSize(QSize available, QSize saved = {}) {
    if (!saved.isValid() || saved.isEmpty())
        saved = QSize(900, 570);
    return saved.boundedTo(available - QSize(24, 52));
}

class PickerCombo : public QComboBox {
    void paintEvent(QPaintEvent* event) override {
        QComboBox::paintEvent(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor("#8b949e"), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.translate(width() - 16, height() / 2);
        painter.drawPolyline(QPolygon{{-4, -2}, {0, 2}, {4, -2}});
    }
};

class Window : public QWidget {
  public:
    Store& store;
    QTabBar tabs;
    QStackedWidget* pages;
    QVBoxLayout* kolLayout;
    Dictations* dictations = nullptr;
    QString kol;
    bool testing;
    QLineEdit search;
    QPushButton pin, tag, onlyPins, tagFilter;
    QString activeTag;
    QLabel tagLabel;
    quint64 pasteRequest = 0;
    PickerCombo filter, order;
    QListWidget list;
    QStackedWidget pane;
    Preview image;
    QPlainTextEdit text;
    QLabel meta, summary, status, empty;
    QPushButton review{"Review secrets"}, pause{"Pause"}, copy{"Copy"}, erase{"Delete"},
        more{"Load more"}, reveal{"Reveal"}, rescan{"Rescan"};
    ui::Views* views;
    QTimer timer;
    QSettings prefs;
    QSystemTrayIcon tray;
    QMenu menu;
    bool paused = false, working = false;
    Clip current;
    int dataVersion = 0;
    bool dirty = false;
    QTimer sharpen;
    explicit Window(Store& s, bool test = false) : store(s), testing(test) {
        setWindowTitle("clipq");
        setMinimumSize(580, 340);
        if (!test)
            protectSecrets = prefs.value("protectSecrets", false).toBool();
        resize(
            pickerSize(screen()->availableSize(), test ? QSize() : prefs.value("windowSize").toSize()));
        auto root = new QVBoxLayout(this);
        root->setContentsMargins(18, 10, 18, 14);
        root->setSpacing(12);
        auto top = new QHBoxLayout;
        tabs.setExpanding(false);
        tabs.setDrawBase(false);
        tabs.addTab(ui::icon(ui::Clipboard), "Clipboard");
        kol = QStandardPaths::findExecutable(
            "kol", {QDir::homePath() + "/.local/bin", "/usr/local/bin", "/usr/bin"});
        if (!kol.isEmpty())
            tabs.addTab(ui::icon(ui::Mic), "Dictations");
        top->addWidget(&tabs);
        top->addStretch();
        top->addWidget(&status);
        top->addWidget(&pause);
        top->addWidget(&review);
        top->addWidget(&rescan);
        root->addLayout(top);
        pages = new QStackedWidget;
        root->addWidget(pages, 1);
        auto history = new QWidget;
        pages->addWidget(history);
        auto base = new QVBoxLayout(history);
        base->setContentsMargins(0, 0, 0, 0);
        base->setSpacing(12);
        auto kolPage = new QWidget;
        pages->addWidget(kolPage);
        kolLayout = new QVBoxLayout(kolPage);
        kolLayout->setContentsMargins(0, 0, 0, 0);
        connect(&tabs, &QTabBar::currentChanged, this, [this](int i) {
            pages->setCurrentIndex(i);
            review.setVisible(!i);
            rescan.setVisible(!i && review.isChecked());
            if (i) {
                if (!dictations)
                    reloadKol();
                dictations->focusSearch();
            } else
                search.setFocus();
        });
        auto tools = new QHBoxLayout;
        search.setPlaceholderText("Search clipboard    Ctrl+F");
        search.setClearButtonEnabled(true);
        ui::searchIcon(search);
        ui::button(erase, ui::Trash, "Delete selected clips (Delete)", QColor("#ff7b72"));
        ui::button(copy, ui::Copy, "Copy without pasting", Qt::white);
        ui::button(pause, ui::Pause, "Pause recording");
        ui::button(review, ui::Shield);
        ui::button(rescan, ui::Refresh, "Rescan history");
        ui::button(more, ui::More);
        ui::button(reveal, ui::Eye);

        filter.addItems({"All types", "Text", "Image", "Link", "Files", "HTML"});
        filter.setAccessibleName("Filter by type");
        order.addItems({"Newest first", "Largest first"});
        order.setAccessibleName("Sort history");
        for (int i = 0; i < filter.count(); ++i)
            filter.setItemIcon(i, ui::icon(ui::Filter));
        for (int i = 0; i < order.count(); ++i)
            order.setItemIcon(i, ui::icon(ui::Sort));
        tools->addWidget(&search, 1);
        ui::button(onlyPins, ui::Pin, "Show pinned clips");
        onlyPins.setCheckable(true);
        ui::button(tagFilter, ui::Tag, "Filter by tag");
        tagFilter.setCheckable(true);
        tools->addWidget(&onlyPins);
        tools->addWidget(&tagFilter);
        tools->addWidget(&filter);
        tools->addWidget(&order);
        base->addLayout(tools);
        auto split = new QSplitter;
        split->setHandleWidth(12);
        list.setSelectionMode(QAbstractItemView::ExtendedSelection);
        list.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list.setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list.setAccessibleName("History");
        split->addWidget(&list);
        auto side = new QFrame;
        side->setObjectName("side");
        auto layout = new QVBoxLayout(side);
        layout->setContentsMargins(16, 16, 16, 16);
        meta.setWordWrap(true);
        layout->addWidget(&meta);
        tagLabel.setTextFormat(Qt::PlainText);
        tagLabel.setWordWrap(true);
        tagLabel.setStyleSheet("color:#58a6ff");
        layout->addWidget(&tagLabel);
        layout->addWidget(&pane, 1);
        pane.addWidget(&empty);
        pane.addWidget(&image);
        pane.addWidget(&text);
        empty.setAlignment(Qt::AlignCenter);
        empty.setWordWrap(true);
        text.setReadOnly(true);
        auto actions = new QHBoxLayout;
        ui::button(pin, ui::Pin, "Pin clip");
        pin.setCheckable(true);
        ui::button(tag, ui::Tag, "Edit tags");
        actions->addWidget(&erase);
        actions->addWidget(&pin);
        actions->addWidget(&tag);
        actions->addStretch();
        actions->addWidget(&reveal);
        actions->addWidget(&copy);
        layout->addLayout(actions);
        split->addWidget(side);
        split->setSizes({400, 520});
        split->setChildrenCollapsible(false);
        base->addWidget(split, 1);
        auto foot = new QHBoxLayout;
        foot->addWidget(&summary);
        foot->addWidget(&more);
        foot->addStretch();
        views = new ui::Views(list, test ? 1 : prefs.value("clipboardView", 1).toInt(), [this](int i) {
            if (!testing)
                prefs.setValue("clipboardView", i);
        });
        foot->addWidget(views);
        base->addLayout(foot);
        review.setCheckable(true);
        rescan.hide();
        copy.setObjectName("copy");
        erase.setObjectName("erase");
        setStyleSheet(R"(
        QWidget{background:#0d1117;color:#e6edf3;font:14px "Noto Sans";selection-background-color:#1f6feb;selection-color:white}
        QLabel{background:transparent;color:#a3adb8;font-size:13px}
        QTabBar::tab{padding:8px 11px;color:#a3adb8;font-weight:600;border-bottom:2px solid transparent}
        QTabBar::tab:selected{color:#e6edf3;border-color:#58a6ff}
        QTabBar::tab:hover{background:#161b22}
        QLineEdit,QComboBox{background:#161b22;border:1px solid #30363d;border-radius:4px;padding:6px 9px}
        QComboBox::drop-down{border:none;width:22px}
        QLineEdit{font-size:15px}
        QLineEdit:focus,QComboBox:focus{border-color:#58a6ff}
        QPushButton{background:transparent;color:#c9d1d9;border:1px solid transparent;border-radius:4px;padding:5px 7px}
        QPushButton:hover{background:#21262d;color:white}
        QPushButton#view{background:#161b22;border:1px solid #30363d;border-radius:0;padding:0}
        QPushButton#view:hover{background:#21262d}
        QPushButton:checked,QPushButton#view:checked{background:#193452;border-color:#58a6ff}
        QPushButton#copy{background:#1f6feb;border-color:#388bfd;padding:0}
        QPushButton#copy:hover{background:#1158c7}
        QPushButton#erase:hover{background:#3b1e23}
        QPushButton:disabled,QPushButton#copy:disabled{background:transparent;border-color:transparent;color:#8b949e}
        QPushButton:focus,QPushButton#view:focus,QPushButton#copy:focus{border-color:#e6edf3}
        QListWidget{border:none;outline:none;background:#0d1117}
        QFrame#side{border:1px solid #30363d;border-radius:4px;background:#161b22}
        QStackedWidget,QPlainTextEdit{background:transparent;border:none;font-size:16px}
        QScrollBar:vertical{background:transparent;width:8px}
        QScrollBar::handle:vertical{background:#484f58;min-height:24px;border-radius:2px}
        QScrollBar::handle:vertical:hover{background:#8b949e}
        QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0}
        QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent}
        QSplitter::handle{background:transparent}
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
        connect(&more, &QPushButton::clicked, this, [this] { refresh(true); });
        connect(&review, &QPushButton::toggled, this, [this](bool on) {
            if (on) {
                activeTag.clear();
                onlyPins.setChecked(false);
                store.scan();
            }
            rescan.setVisible(on);
            ui::button(review, on ? ui::Check : ui::Shield);
            review.setText(on ? "Done" : "Review secrets");
            search.clear();
            filter.setCurrentIndex(0);
            refresh();
        });
        connect(&rescan, &QPushButton::clicked, this, [this] {
            store.scan();
            refresh();
        });
        connect(&list, &QListWidget::itemSelectionChanged, this, [this] { preview(); });
        connect(&list, &QListWidget::itemClicked, this, [this](auto item) {
            if (QApplication::keyboardModifiers() == Qt::NoModifier && item->isSelected() &&
                item->data(Qt::UserRole).toLongLong() == current.id)
                copyCurrent(true);
        });
        list.setContextMenuPolicy(Qt::CustomContextMenu);
        connect(&list, &QListWidget::customContextMenuRequested, this, [this](QPoint pos) {
            auto item = list.itemAt(pos);
            if (!item)
                return;
            list.setCurrentItem(item, QItemSelectionModel::ClearAndSelect);
            QMenu actions(this);
            auto add = [&](QPushButton& b, QString label) {
                auto action = actions.addAction(b.icon(), label, &b, &QPushButton::click);
                action->setEnabled(b.isEnabled());
            };
            add(copy, "Copy without pasting");
            add(pin, pin.toolTip());
            add(tag, "Edit tags");
            actions.addSeparator();
            add(erase, "Delete");
            actions.exec(list.viewport()->mapToGlobal(pos));
        });
        connect(&onlyPins, &QPushButton::toggled, this, [this] { refresh(); });
        connect(&tagFilter, &QPushButton::clicked, this, [this] {
            QMenu menu(this);
            auto all = menu.addAction("All tags");
            auto tags = store.tags();
            if (tags.isEmpty())
                menu.addAction("Add tags from the preview")->setEnabled(false);
            for (auto name : tags)
                menu.addAction(name)->setData(name);
            auto picked = menu.exec(tagFilter.mapToGlobal(QPoint(0, tagFilter.height())));
            if (picked) {
                activeTag = picked == all ? QString() : picked->data().toString();
                refresh();
            }
            tagFilter.setChecked(!activeTag.isEmpty());
        });
        connect(&pin, &QPushButton::clicked, this, [this](bool on) {
            auto id = current.id;
            if (!id)
                return;
            store.pin(id, on);
            refresh(false, id);
        });
        connect(&tag, &QPushButton::clicked, this, [this] {
            auto id = current.id;
            if (!id)
                return;
            bool ok = false;
            QString names = QInputDialog::getText(this, "Edit tags", "Tags separated by commas",
                                                  QLineEdit::Normal, current.tags.join(", "), &ok);
            if (ok) {
                store.setTags(id, names.split(','));
                refresh(false, id);
            }
        });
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
            ui::button(pause, paused ? ui::Resume : ui::Pause,
                       paused ? "Resume recording" : "Pause recording");
            updateStatus();
        });
        auto key = [this](QKeySequence k, auto fn) {
            connect(new QShortcut(k, this), &QShortcut::activated, this, fn);
        };
        key(QKeySequence("Ctrl+Tab"), [this] {
            if (tabs.count() > 1)
                tabs.setCurrentIndex(1 - tabs.currentIndex());
        });
        key(QKeySequence::Find, [this] {
            if (tabs.currentIndex())
                return dictations->focusSearch();
            search.setFocus();
            search.selectAll();
        });
        key(Qt::Key_Escape, [this] {
            if (tabs.currentIndex()) {
                if (!dictations->clearQuery())
                    close();
                return;
            }
            if (search.text().isEmpty())
                close();
            else
                search.clear();
        });
        auto copyActive = [this] {
            if (tabs.currentIndex())
                dictations->activatePaste();
            else
                copyCurrent(true);
        };
        key(Qt::Key_Return, copyActive);
        key(Qt::Key_Enter, copyActive);
        auto del = new QShortcut(QKeySequence::Delete, &list);
        del->setContext(Qt::WidgetShortcut);
        connect(del, &QShortcut::activated, &erase, &QPushButton::click);
        qApp->installEventFilter(this);
        // Show the cached thumbnail immediately while moving through images.
        sharpen.setSingleShot(true);
        connect(&sharpen, &QTimer::timeout, this, [this] {
            if (current.type == "Image" && pane.currentWidget() == &image)
                image.setImage(QPixmap::fromImage(QImage::fromData(current.data)));
        });
        if (!test && (QSystemTrayIcon::isSystemTrayAvailable() ||
                      QCoreApplication::arguments().contains("--background"))) {
            tray.setIcon(
                QIcon::fromTheme("edit-paste", style()->standardIcon(QStyle::SP_FileDialogListView)));
            tray.setToolTip("clipq");
            menu.addAction("Open clipq", this, [this] { open(); });
            menu.addAction("Pause or resume", &pause, &QPushButton::click);
            auto protection = menu.addAction("Protect secrets");
            protection->setCheckable(true);
            protection->setChecked(protectSecrets);
            connect(protection, &QAction::toggled, this, [this](bool enabled) {
                if (enabled)
                    store.scan();
                protectSecrets = enabled;
                prefs.setValue("protectSecrets", enabled);
                refresh();
                clearKol();
                if (tabs.currentIndex())
                    reloadKol();
            });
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
        qApp->removeEventFilter(this);
        tray.setContextMenu(nullptr);
    }
    bool eventFilter(QObject* obj, QEvent* e) override {
        if (e->type() != QEvent::KeyPress || QApplication::activePopupWidget())
            return false;
        auto widget = qobject_cast<QWidget*>(obj);
        auto key = static_cast<QKeyEvent*>(e);
        if (!widget || widget->window() != this || key->modifiers() != Qt::NoModifier ||
            (key->key() != Qt::Key_Up && key->key() != Qt::Key_Down))
            return false;
        int step = key->key() == Qt::Key_Down ? 1 : -1;
        if (tabs.currentIndex()) {
            if (dictations)
                dictations->navigate(step);
        } else {
            if (timer.isActive())
                refresh();
            int next = list.currentRow() + step;
            if (next == list.count() && !more.isHidden())
                refresh(true);
            if (list.count()) {
                next = (next + list.count()) % list.count();
                list.setCurrentRow(next, QItemSelectionModel::ClearAndSelect);
                list.scrollToItem(list.currentItem());
            }
        }
        return true;
    }
    void clearKol() {
        delete dictations;
        dictations = nullptr;
    }
    void reloadKol() {
        clearKol();
        dictations = new Dictations(pages, kol);
        dictations->paste = [this] { finishPaste(); };
        kolLayout->addWidget(dictations);
        dictations->focusSearch();
    }
    void refreshActive() {
        if (tabs.currentIndex())
            reloadKol();
        else
            refresh();
    }
    void resizeEvent(QResizeEvent* e) override {
        QWidget::resizeEvent(e);
        if (testing || !isVisible())
            return;
        if (!isMaximized() && !isFullScreen() && !isMinimized())
            prefs.setValue("windowSize", e->size());
    }
    void open() {
        ++pasteRequest;
        tabs.setCurrentIndex(0);
        auto screenAtCursor = QGuiApplication::screenAt(QCursor::pos());
        auto area = (screenAtCursor ? screenAtCursor : screen())->availableGeometry();
        resize(pickerSize(area.size(), testing ? size() : prefs.value("windowSize", size()).toSize()));
        if (!QGuiApplication::platformName().startsWith("wayland"))
            move(area.center() - rect().center());
        if (dirty || timer.isActive() || dataVersion != store.dataVersion())
            refresh();
        if (list.count()) {
            if (list.currentRow() != 0 || list.selectedItems().size() != 1)
                list.setCurrentRow(0, QItemSelectionModel::ClearAndSelect);
            list.scrollToTop();
        }
        showNormal();
        raise();
        activateWindow();
        search.setFocus();
        search.selectAll();
    }
    void updateStatus() { status.setText(!working ? "Recorder unavailable" : paused ? "Paused" : ""); }
    void refresh(bool append = false, qint64 keep = 0) {
        if (!append) {
            dataVersion = store.dataVersion();
            dirty = false;
        }
        if (!activeTag.isEmpty() && !store.tags().contains(activeTag, Qt::CaseInsensitive))
            activeTag.clear();
        tagFilter.setChecked(!activeTag.isEmpty());
        tagFilter.setToolTip(activeTag.isEmpty() ? "Filter by tag" : "Filter by tag · " + activeTag);
        int preferred = 0;
        QSignalBlocker block(list);
        timer.stop();
        if (!append)
            list.clear();
        auto rows = store.find(search.text(), filter.currentIndex() ? filter.currentText() : QString(),
                               review.isChecked(), order.currentIndex(), list.count(), activeTag,
                               onlyPins.isChecked());
        for (auto& c : rows) {
            const auto title = c.needsReveal(review.isChecked()) ? QString("Hidden clip")
                               : c.type == "Image"               ? QString()
                                                                 : c.text.simplified();
            if (c.id == keep)
                preferred = list.count();
            auto item = new QListWidgetItem(title, &list);
            item->setData(Qt::UserRole + 2, c.pinned);
            if (c.type == "Image")
                item->setData(Qt::AccessibleTextRole, "Image");
            item->setData(Qt::UserRole, c.id);
            if (!c.needsReveal(review.isChecked()) && !c.thumb.isEmpty()) {
                QPixmap pix;
                pix.loadFromData(c.thumb);
                item->setIcon(pix);
            }
        }
        views->apply();
        more.setVisible(rows.size() == 100);
        summary.setText(QString("%1 shown   ·   %2 saved").arg(list.count()).arg(store.count()));
        if (!append && list.count())
            list.setCurrentRow(preferred);
        if (!activeTag.isEmpty()) {
            summary.setTextFormat(Qt::PlainText);
            summary.setText("#" + activeTag.left(18) + "  ·  " + QString::number(list.count()) +
                            " shown");
        }
        preview();
    }
    void preview(bool showSecret = false) {
        sharpen.stop();
        auto selected = list.selectedItems();
        current =
            selected.size() == 1 ? store.get(selected.first()->data(Qt::UserRole).toLongLong()) : Clip{};
        bool hidden = current.id && current.needsReveal(review.isChecked()) && !showSecret;
        erase.setEnabled(!selected.empty());
        reveal.setVisible(hidden);
        copy.setEnabled(current.id && !hidden);
        pin.setEnabled(current.id);
        pin.setChecked(current.pinned);
        pin.setToolTip(current.pinned ? "Unpin clip" : "Pin clip");
        pin.setAccessibleName(pin.toolTip());
        tag.setEnabled(current.id);
        tagLabel.setVisible(!current.tags.isEmpty() && !hidden);
        tagLabel.setText("#" + current.tags.join("   #").left(100));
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
            auto thumb = selected.first()->icon();
            if (testing || thumb.isNull())
                image.setImage(QPixmap::fromImage(QImage::fromData(current.data)));
            else {
                image.setImage(thumb.pixmap(160, 120));
                sharpen.start(70);
            }
            pane.setCurrentWidget(&image);
        } else {
            text.setPlainText(current.text.left(200000));
            pane.setCurrentWidget(&text);
        }
    }
    void finishPaste() {
        auto request = ++pasteRequest;
        QPointer<const QMimeData> data = QApplication::clipboard()->mimeData();
        hide();
        QTimer::singleShot(120, this, [this, request, data] {
            if (isVisible() || request != pasteRequest || !data ||
                data != QApplication::clipboard()->mimeData())
                return;
            if (!sendPaste()) {
                if (tray.isVisible())
                    tray.showMessage("clipq",
                                     "Copied. Use Ctrl+V to paste. Automatic paste needs ydotool.");
                else {
                    open();
                    summary.setText("Copied · Paste with Ctrl+V");
                }
            }
        });
    }
    void copyCurrent(bool paste = false) {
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
        if (!tray.isVisible() && !paste)
            summary.setText("Copied    ·    Paste with Ctrl+V");
        if (paste)
            finishPaste();
        else if (tray.isVisible())
            hide();
    }
    void hideEvent(QHideEvent* e) override {
        tabs.setCurrentIndex(0);
        clearKol();
        search.clear();
        if (current.needsReveal(review.isChecked()))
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
        VERIFY(!protectSecrets)
        VERIFY(chooseFormat({"text/plain", "x-kde-passwordManagerHint"}) == "text/plain")
        VERIFY(s.add("text/plain", "password=sample"))
        VERIFY(s.find().first().reason.isEmpty())
        s.scan();
        VERIFY(!s.find().first().reason.isEmpty() && !s.find().first().needsReveal(true))
        s.remove({s.find().first().id});
        protectSecrets = true;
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
        VERIFY(pickerSize({1646, 1029}) == QSize(900, 570))
        VERIFY(pickerSize({1646, 1029}, {1070, 630}) == QSize(1070, 630))
        VERIFY(pickerSize({800, 600}, {1070, 630}) == QSize(776, 548))
        Window w(s, true);
        w.working = true;
        w.updateStatus();
        w.show();
        qApp->processEvents();
        auto id = w.current.id;
        w.pin.click();
        VERIFY(s.get(id).pinned && s.find({}, {}, false, false, 0, {}, true).size() == 1)
        s.setTags(id, {" Sample ", "sample", "art", ""});
        VERIFY(s.tags(id).size() == 2 && s.find({}, "Image", false, false, 0, "ART").size() == 1)
        w.refresh();
        VERIFY(w.pane.currentWidget() == &w.image)
        VERIFY(w.size() == pickerSize(w.screen()->availableSize()))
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
        auto arrow = [](QWidget* target, int key) {
            QKeyEvent e(QEvent::KeyPress, key, Qt::NoModifier);
            QApplication::sendEvent(target, &e);
        };
        for (auto target : QList<QWidget*>{&w.search, &w.tabs, &w.filter, &w.copy, &w.text,
                                           w.views->findChild<QPushButton*>(), &w.list}) {
            arrow(target, Qt::Key_Down);
            VERIFY(w.list.currentRow() == 1 && w.current.text == "Meet at the north entrance")
            arrow(target, Qt::Key_Up);
            VERIFY(w.list.currentRow() == 0 && w.current.type == "Image")
        }
        arrow(&w.search, Qt::Key_Up);
        VERIFY(w.list.currentRow() == w.list.count() - 1)
        w.search.setText("north");
        arrow(&w.search, Qt::Key_Down);
        VERIFY(w.list.count() == 1 && w.current.text == "Meet at the north entrance")
        w.search.clear();
        arrow(&w.search, Qt::Key_Up);
        VERIFY(previewTime(0) == "CopyQ import")
        VERIFY(w.list.currentItem()->text() == "Bring the spare key upstairs")
        VERIFY(w.copy.isEnabled() && w.reveal.isHidden())
        VERIFY(w.text.toPlainText() == "Bring the spare key upstairs")
        w.review.click();
        VERIFY(w.list.count() == 1 && !w.copy.isEnabled())
        w.reveal.click();
        VERIFY(w.copy.isEnabled())
        protectSecrets = false;
        w.refresh();
        VERIFY(w.copy.isEnabled() && w.reveal.isHidden())
        protectSecrets = true;
        w.review.click();
        w.views->select(4);
        VERIFY(w.list.item(0)->sizeHint().height() >= 124)
        w.filter.setCurrentText("Link");
        VERIFY(w.list.count() == 1)
        VERIFY(legacy.exec("UPDATE items SET reason='Review suggested' WHERE kind='Image'"))
    }
    Store reopened(file);
    VERIFY(reopened.count() == 6)
    VERIFY(reopened.find().first().pinned && reopened.tags().size() == 2)
    VERIFY(reopened.add("text/plain", "newer sample"))
    VERIFY(reopened.find().first().pinned)
    auto newer = reopened.find("newer sample").first().id;
    reopened.setTags(newer, {"temporary"});
    reopened.remove({newer});
    VERIFY(reopened.tags().size() == 2)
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
        VERIFY(q.exec(
            "INSERT INTO items(id,kind,body,bytes,created) VALUES(-1,'Text','Archive fixture',15,0)"))
        VERIFY(reopened.find("archive fixture").first().id == -1)
        Window w(reopened, true);
        w.show();
        w.list.setCurrentRow(99);
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        QApplication::sendEvent(&w.order, &down);
        VERIFY(w.list.count() == 200 && w.list.currentRow() == 100)
    }
    return 0;
}
static int forwardCommand(const QString& name, const QString& action) {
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

int main(int argc, char** argv) {
#ifdef Q_OS_UNIX
    umask(0077);
#endif
    if (argc == 2 && QByteArray(argv[1]) == "--version") {
        puts("clipq 0.1.7");
        return 0;
    }
    if (argc == 2 && QByteArray(argv[1]) == "--help") {
        puts("clipq [show | activate | review | --background | status | latest-image | --version | "
             "--help]");
        return 0;
    }
    // A running picker only needs a local socket message. Avoid loading GUI and Wayland twice.
    const QByteArray request = argc == 1 ? "show" : argv[1];
    if (request == "show" || request == "review" || request == "status" || request == "activate") {
        QCoreApplication clientApp(argc, argv);
        clientApp.setApplicationName("clipq");
        clientApp.setOrganizationName("clipq");
        auto name = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/control";
        if (request == "activate")
            return forwardCommand(name, "show");
        if (request == "status" || QFileInfo::exists(name)) {
            int result = forwardCommand(name, QString::fromLatin1(request));
            if (!result || request == "status")
                return result;
        }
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
    app.setApplicationVersion("0.1.7");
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
            return forwardCommand(name, action);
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
                                       {"protectSecrets", protectSecrets},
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
                        w.list.currentRow() > 0) {
                        w.dirty = true;
                        w.summary.setText("New clips saved   ·   Ctrl+R to refresh");
                    } else
                        w.refresh();
                }
            } catch (...) {
                w.status.setText("Could not save clip");
            }
        };
        QObject::connect(new QShortcut(QKeySequence::Refresh, &w), &QShortcut::activated, &w,
                         [&] { w.refreshActive(); });
        QObject::connect(new QShortcut(QKeySequence("Ctrl+R"), &w), &QShortcut::activated, &w,
                         [&] { w.refreshActive(); });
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
