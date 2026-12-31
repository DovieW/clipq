#pragma once
#include <QtWidgets>

namespace ui {
enum Symbol {
    Clipboard,
    Mic,
    Search,
    Pause,
    Resume,
    Copy,
    Trash,
    Shield,
    Refresh,
    Eye,
    More,
    Check,
    Filter,
    Sort,
    Pin,
    Tag,
    Dense,
    Normal,
    Double,
    Triple,
    Large
};

inline QIcon icon(Symbol symbol, QColor color = QColor("#c9d1d9")) {
    QPixmap pix(72, 72);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(3, 3);
    p.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    auto line = [&](int x, int y, int x2, int y2) { p.drawLine(x, y, x2, y2); };
    auto box = [&](int x, int y, int w, int h) { p.drawRoundedRect(x, y, w, h, 1.5, 1.5); };
    switch (symbol) {
    case Clipboard:
        box(8, 2, 8, 5);
        p.drawPolyline(QPolygon{{8, 5}, {4, 5}, {4, 22}, {20, 22}, {20, 5}, {16, 5}});
        break;
    case Mic:
        p.drawRoundedRect(9, 2, 6, 12, 3, 3);
        p.drawArc(5, 4, 14, 14, 180 * 16, 180 * 16);
        line(12, 18, 12, 22);
        line(9, 22, 15, 22);
        break;
    case Search:
        p.drawEllipse(3, 3, 13, 13);
        line(15, 15, 21, 21);
        break;
    case Pause:
        box(5, 4, 4, 16);
        box(15, 4, 4, 16);
        break;
    case Resume:
        p.drawPolygon(QPolygon{{6, 3}, {20, 12}, {6, 21}});
        break;
    case Copy:
        box(9, 9, 12, 12);
        p.drawPolyline(QPolygon{{5, 15}, {3, 15}, {3, 3}, {15, 3}, {15, 5}});
        break;
    case Trash:
        line(3, 6, 21, 6);
        p.drawPolyline(QPolygon{{5, 6}, {6, 21}, {18, 21}, {19, 6}});
        p.drawPolyline(QPolygon{{9, 6}, {9, 3}, {15, 3}, {15, 6}});
        line(10, 10, 10, 17);
        line(14, 10, 14, 17);
        break;
    case Shield:
        p.drawPolygon(QPolygon{{12, 2}, {20, 5}, {20, 13}, {18, 17}, {12, 22}, {6, 17}, {4, 13}, {4, 5}});
        line(12, 8, 12, 12);
        line(12, 15, 12, 15);
        break;
    case Refresh:
        p.drawArc(4, 4, 16, 16, 40 * 16, 280 * 16);
        p.drawPolyline(QPolygon{{19, 3}, {19, 8}, {14, 8}});
        break;
    case Eye:
        p.drawEllipse(9, 9, 6, 6);
        p.drawPolygon(QPolygon{{2, 12}, {6, 7}, {12, 5}, {18, 7}, {22, 12}, {18, 17}, {12, 19}, {6, 17}});
        break;
    case More:
        p.drawPolyline(QPolygon{{5, 9}, {12, 16}, {19, 9}});
        break;
    case Check:
        p.drawPolyline(QPolygon{{4, 12}, {10, 18}, {20, 6}});
        break;
    case Filter:
        p.drawPolygon(QPolygon{{3, 4}, {21, 4}, {14, 12}, {14, 18}, {10, 21}, {10, 12}});
        break;
    case Sort:
        line(3, 5, 15, 5);
        line(3, 11, 11, 11);
        line(3, 17, 7, 17);
        line(18, 5, 18, 20);
        p.drawPolyline(QPolygon{{14, 16}, {18, 20}, {22, 16}});
        break;
    case Pin:
        p.drawPolygon(
            QPolygon{{11, 3}, {21, 13}, {17, 13}, {13, 17}, {13, 21}, {3, 11}, {7, 11}, {11, 7}});
        line(8, 16, 3, 21);
        break;
    case Tag:
        p.drawPolygon(QPolygon{{3, 3}, {12, 3}, {22, 13}, {13, 22}, {3, 12}});
        p.drawEllipse(7, 7, 2, 2);
        break;
    case Dense:
        for (int y : {4, 8, 12, 16, 20})
            line(3, y, 21, y);
        break;
    case Normal:
        for (int y : {5, 12, 19})
            line(3, y, 21, y);
        break;
    case Double:
        for (int y : {4, 15}) {
            line(3, y, 21, y);
            line(3, y + 4, 14, y + 4);
        }
        break;
    case Triple:
        for (int y : {4, 10, 16}) {
            line(3, y, 6, y);
            line(10, y, 21, y);
        }
        break;
    case Large:
        box(3, 3, 18, 18);
        p.drawPolyline(QPolygon{{3, 17}, {9, 10}, {14, 15}, {17, 12}, {21, 16}});
        p.drawEllipse(14, 6, 2, 2);
        break;
    }
    p.end();
    QIcon result(pix);
    result.addPixmap(pix, QIcon::Active);
    return result;
}
inline void button(QPushButton& b, Symbol symbol, QString name = {}, QColor color = QColor("#c9d1d9")) {
    b.setIcon(icon(symbol, color));
    b.setIconSize({18, 18});
    if (!name.isEmpty()) {
        b.setAccessibleName(name);
        b.setToolTip(name);
        b.setText({});
        b.setFixedSize(34, 32);
    }
}
inline void searchIcon(QLineEdit& search) {
    auto action = search.addAction(icon(Search), QLineEdit::LeadingPosition);
    QObject::connect(action, &QAction::triggered, &search, [&search] { search.setFocus(); });
}

// Leave a gutter between the selection background and the scroll track.
class Rows : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    int lines = 1;
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        p->save();
        QRect area = option.rect.adjusted(0, 0, -7, 0);
        bool selected = option.state & QStyle::State_Selected;
        if (selected || (option.state & QStyle::State_MouseOver))
            p->fillRect(area, selected ? "#193452" : "#21262d");
        if (selected)
            p->fillRect(QRect(area.topLeft(), QSize(3, area.height())), QColor("#58a6ff"));
        area.adjust(10, 3, -8, -3);
        if (index.data(Qt::UserRole + 2).toBool()) {
            static const QIcon pin = icon(Pin, QColor("#58a6ff"));
            pin.paint(p, QRect(area.right() - 16, area.center().y() - 8, 16, 16));
            area.adjust(0, 0, -24, 0);
        }
        p->setClipRect(area);
        auto thumbnail = index.data(Qt::DecorationRole).value<QIcon>();
        if (!thumbnail.isNull()) {
            thumbnail.paint(p, area, Qt::AlignLeft | Qt::AlignVCenter);
        } else {
            p->setPen(QColor("#e6edf3"));
            p->setFont(option.font);
            QTextLayout text(index.data().toString(), option.font);
            QTextOption wrap;
            wrap.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
            text.setTextOption(wrap);
            text.beginLayout();
            qreal height = 0;
            for (int i = 0; i < lines; ++i) {
                auto row = text.createLine();
                if (!row.isValid())
                    break;
                row.setLineWidth(area.width());
                height += row.height();
            }
            text.endLayout();
            qreal y = area.y() + (area.height() - height) / 2;
            for (int i = 0; i < text.lineCount(); ++i) {
                auto row = text.lineAt(i);
                if (i == lines - 1) {
                    auto tail = text.text().mid(row.textStart());
                    p->drawText(QRectF(area.x(), y, area.width(), row.height()),
                                Qt::AlignVCenter | Qt::AlignLeft,
                                option.fontMetrics.elidedText(tail, Qt::ElideRight, area.width()));
                } else
                    row.draw(p, {qreal(area.x()), y});
                y += row.height();
            }
        }
        p->restore();
    }
};
class Views : public QWidget {
    QListWidget& list;
    Rows* rows;
    QButtonGroup group;

  public:
    Views(QListWidget& list, int mode, std::function<void(int)> save)
        : list(list), rows(new Rows(&list)) {
        list.setItemDelegate(rows);
        list.setMouseTracking(true);
        auto layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        QStringList names = {"Compact", "Standard", "Two lines", "Three lines", "Large preview"};
        for (int i = 0; i < 5; ++i) {
            auto b = new QPushButton;
            button(*b, Symbol(Dense + i), names[i]);
            b->setObjectName("view");
            b->setCheckable(true);
            group.addButton(b, i);
            layout->addWidget(b);
        }
        group.button(qBound(0, mode, 4))->setChecked(true);
        connect(&group, &QButtonGroup::idClicked, this, [this, save](int i) {
            apply();
            save(i);
        });
    }
    void select(int i) { group.button(i)->click(); }
    void apply() {
        static constexpr int counts[] = {1, 1, 2, 3, 5};
        static constexpr int heights[] = {30, 42, 58, 80, 124};
        int i = group.checkedId();
        rows->lines = counts[i];
        int h = qMax(heights[i], list.fontMetrics().height() * rows->lines + 8);
        list.setIconSize({h - 8, h - 8});
        for (int j = 0; j < list.count(); ++j)
            list.item(j)->setSizeHint({0, h});
        if (list.currentItem())
            list.scrollToItem(list.currentItem());
        list.viewport()->update();
    }
};
} // namespace ui
