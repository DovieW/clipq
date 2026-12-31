#pragma once
#include "controls.h"
#include "display_time.h"
#include "store.h"

// Use Kol's read-only CLI. Search terms never leave this process.
class Dictations final : public QWidget {
    QString program;
    QLineEdit search;
    QListWidget rows;
    ui::Views* views;
    QPlainTextEdit body;
    QPushButton more{"Load older"}, copy{"Copy text"}, reveal{"Reveal"};
    QLabel info, timestamp;
    int offset = 0;
    int generation = 0, pendingPaste = -1;
    QString transcript;
    void fetch(QStringList args, std::function<void(QJsonValue)> ready) {
        auto proc = new QProcess(this);
        proc->setStandardErrorFile(QProcess::nullDevice());
        proc->setStandardInputFile(QProcess::nullDevice());
        connect(proc, &QProcess::errorOccurred, this, [this, proc](auto) {
            info.setText("Kol history unavailable. Check your Kol installation.");
            more.setEnabled(true);
            if (proc->state() == QProcess::NotRunning)
                proc->deleteLater();
        });
        connect(proc, &QProcess::finished, this, [this, proc, ready](int exitCode, auto) {
            auto result = QJsonDocument::fromJson(proc->readAllStandardOutput()).object();
            proc->deleteLater();
            if (exitCode || !result["ok"].toBool()) {
                info.setText("Kol couldn't read history. Try again.");
                more.setEnabled(true);
                return;
            }
            ready(result["data"]);
        });
        QTimer::singleShot(8000, proc, [proc] {
            if (proc->state() != QProcess::NotRunning)
                proc->kill();
        });
        proc->start(program, QStringList{"history"} + args + QStringList{"--json"});
    }
    void load() {
        more.setEnabled(false);
        info.setText("Reading Kol…");
        fetch({"list", "--offset", QString::number(offset), "--limit", "50"}, [this](QJsonValue data) {
            auto page = data.toArray();
            offset += page.size();
            for (auto row : page) {
                auto obj = row.toObject();
                auto title = obj["preview"].toString().simplified();
                auto id = obj["id"].toString();
                if (!QRegularExpression("^[A-Za-z0-9_-]{1,80}$").match(id).hasMatch() || title.isEmpty())
                    continue;
                auto label = !protectSecrets || risk(title).isEmpty() ? title.left(100)
                                                                      : QString("Hidden preview");
                auto item = new QListWidgetItem(label, &rows);
                item->setData(Qt::UserRole + 1, obj["created"].toInteger());
                item->setData(Qt::UserRole, id);
            }
            views->apply();
            more.setEnabled(true);
            more.setVisible(page.size() == 50);
            info.setText(rows.count() ? QString("%1 loaded from Kol").arg(rows.count())
                                      : "No dictations to show");
            filter();
        });
    }
    void filter() {
        rows.setCurrentRow(-1);
        reset();
        int first = -1;
        for (int i = 0; i < rows.count(); ++i) {
            auto row = rows.item(i);
            row->setHidden(!row->text().contains(search.text(), Qt::CaseInsensitive));
            if (first < 0 && !row->isHidden())
                first = i;
        }
        rows.setCurrentRow(first);
    }
    void reset() {
        ++generation;
        pendingPaste = -1;
        timestamp.clear();
        timestamp.hide();
        transcript.clear();
        body.clear();
        copy.setEnabled(false);
        reveal.hide();
    }
    void display() {
        body.setPlainText(transcript);
        copy.setEnabled(!transcript.isEmpty());
        reveal.hide();
    }

  public:
    void focusSearch() {
        search.setFocus();
        search.selectAll();
    }
    std::function<void()> paste;
    void activatePaste() {
        if (!isVisible() || !window()->isActiveWindow() || !paste)
            return;
        if (!copy.isEnabled()) {
            if (transcript.isEmpty() && rows.currentItem()) {
                pendingPaste = generation;
                QTimer::singleShot(800, this, [this, id = generation] {
                    if (id == pendingPaste)
                        pendingPaste = -1;
                });
            }
            return;
        }
        pendingPaste = -1;
        copy.click();
        QTimer::singleShot(0, this, [this, id = generation] {
            if (id == generation && isVisible())
                paste();
        });
    }
    bool clearQuery() {
        if (search.text().isEmpty())
            return false;
        search.clear();
        return true;
    }
    Dictations(QWidget* parent, QString path) : QWidget(parent), program(path) {
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(12);
        search.setClearButtonEnabled(true);
        for (auto direction : {Qt::Key_Up, Qt::Key_Down}) {
            auto shortcut = new QShortcut(QKeySequence(direction), &search);
            shortcut->setContext(Qt::WidgetShortcut);
            connect(shortcut, &QShortcut::activated, this, [this, direction] {
                int step = direction == Qt::Key_Up ? -1 : 1;
                for (int i = rows.currentRow() + step; i >= 0 && i < rows.count(); i += step)
                    if (!rows.item(i)->isHidden()) {
                        rows.setCurrentRow(i);
                        break;
                    }
            });
        }
        copy.setObjectName("copy");
        search.setPlaceholderText("Search loaded Kol previews");
        layout->addWidget(&search);
        auto splitter = new QSplitter;
        splitter->addWidget(&rows);
        splitter->setHandleWidth(12);
        splitter->setChildrenCollapsible(false);
        rows.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        rows.setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        auto preview = new QFrame;
        preview->setObjectName("side");
        auto column = new QVBoxLayout(preview);
        column->setContentsMargins(16, 16, 16, 16);
        timestamp.setObjectName("dictationTime");
        column->addWidget(&timestamp);
        column->addWidget(&body, 1);
        splitter->addWidget(preview);
        splitter->setSizes({400, 520});
        layout->addWidget(splitter, 1);
        body.setReadOnly(true);
        body.setPlaceholderText("Choose a dictation to read it. Manage originals in Kol.");
        auto foot = new QHBoxLayout;
        foot->addWidget(&info);
        foot->addWidget(&more);
        foot->addStretch();
        views = new ui::Views(rows, QSettings().value("dictationsView", 1).toInt(),
                              [](int i) { QSettings().setValue("dictationsView", i); });
        foot->addWidget(views);
        ui::button(copy, ui::Copy, "Copy without pasting", Qt::white);
        ui::button(more, ui::More);
        ui::button(reveal, ui::Eye);
        ui::searchIcon(search);
        auto actions = new QHBoxLayout;
        actions->addStretch();
        actions->addWidget(&reveal);
        actions->addWidget(&copy);
        column->addLayout(actions);
        layout->addLayout(foot);
        reset();
        for (auto b : {&more, &copy, &reveal})
            b->setAutoDefault(false);
        connect(&search, &QLineEdit::textChanged, this, [this] { filter(); });
        connect(&more, &QPushButton::clicked, this, [this] { load(); });
        connect(&rows, &QListWidget::currentItemChanged, this, [this](auto item) {
            reset();
            if (!item)
                return;
            auto created = item->data(Qt::UserRole + 1).toLongLong();
            if (created > 0) {
                timestamp.setText(previewTime(created));
                timestamp.show();
            }
            int request = generation;
            fetch({"show", item->data(Qt::UserRole).toString()}, [this, request](QJsonValue v) {
                if (request != generation)
                    return;
                transcript = v.toObject()["text"].toString();
                if (protectSecrets && !risk(transcript).isEmpty()) {
                    body.setPlainText("Possible sensitive text");
                    reveal.show();
                } else {
                    display();
                    if (pendingPaste == generation && copy.isEnabled())
                        activatePaste();
                }
            });
        });
        connect(&reveal, &QPushButton::clicked, this, [this] { display(); });
        connect(&copy, &QPushButton::clicked, this, [this] {
            auto data = new QMimeData;
            data->setText(transcript);
            data->setData("application/x-clipq-transient", "1");
            QApplication::clipboard()->setMimeData(data);
            info.setText("Copied to system clipboard");
        });
        connect(&rows, &QListWidget::itemClicked, this, [this](auto item) {
            if (QApplication::keyboardModifiers() == Qt::NoModifier && item == rows.currentItem())
                activatePaste();
        });
        focusSearch();
        load();
    }
};
