#pragma once
#include "display_time.h"
#include "store.h"

// Use Kol's read-only CLI. Search terms never leave this process.
class Dictations final : public QDialog {
    QString program;
    QLineEdit search;
    QListWidget rows;
    QPlainTextEdit body;
    QPushButton more{"Load older"}, copy{"Copy text"}, reveal{"Reveal"};
    QLabel info, timestamp;
    int offset = 0;
    int generation = 0;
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
                auto label = risk(title, true).isEmpty() ? title.left(100) : QString("Hidden preview");
                auto item = new QListWidgetItem(label, &rows);
                item->setData(Qt::UserRole + 1, obj["created"].toInteger());
                item->setData(Qt::UserRole, id);
                item->setSizeHint({0, 44});
            }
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
        for (int i = 0; i < rows.count(); ++i)
            rows.item(i)->setHidden(!rows.item(i)->text().contains(search.text(), Qt::CaseInsensitive));
    }
    void reset() {
        ++generation;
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
    Dictations(QWidget* parent, QString path) : QDialog(parent), program(path) {
        setWindowTitle("Dictations · Kol");
        const auto available = screen()->availableSize();
        resize(QSize(qBound(600, qRound(available.width() * 0.39), 720),
                     qBound(330, qRound(available.height() * 0.41), 420))
                   .boundedTo(available));
        auto layout = new QVBoxLayout(this);
        search.setPlaceholderText("Search loaded Kol previews");
        layout->addWidget(&search);
        auto splitter = new QSplitter;
        splitter->addWidget(&rows);
        auto preview = new QWidget;
        auto column = new QVBoxLayout(preview);
        column->setContentsMargins(0, 0, 0, 0);
        timestamp.setObjectName("dictationTime");
        column->addWidget(&timestamp);
        column->addWidget(&body, 1);
        splitter->addWidget(preview);
        splitter->setSizes({380, 520});
        layout->addWidget(splitter);
        body.setReadOnly(true);
        body.setPlaceholderText("Choose a dictation to read it. Manage originals in Kol.");
        auto foot = new QHBoxLayout;
        foot->addWidget(&info);
        foot->addWidget(&more);
        foot->addStretch();
        foot->addWidget(&reveal);
        foot->addWidget(&copy);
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
                if (!risk(transcript, true).isEmpty()) {
                    body.setPlainText("Possible sensitive text");
                    reveal.show();
                } else
                    display();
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
        load();
    }
};
