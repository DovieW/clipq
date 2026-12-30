#include "dictations.h"
#include <QTest>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    Dictations view(nullptr, QDir::homePath() + "/.local/bin/kol");
    view.show();
    auto list = view.findChild<QListWidget*>();
    auto body = view.findChild<QPlainTextEdit*>();
    if (!QTest::qWaitFor([&] { return list->count() == 1; }, 5000))
        return 1;
    list->setCurrentRow(0);
    if (!QTest::qWaitFor([&] { return body->toPlainText() == "Sample dictation"; }, 5000))
        return 2;
    view.findChild<QLineEdit*>()->setText("unmatched phrase");
    if (!list->item(0)->isHidden() || !body->toPlainText().isEmpty())
        return 3;
    return 0;
}
