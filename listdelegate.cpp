#include "listdelegate.h"

#include <QAbstractItemModel>
#include <QDebug>
#include <QLineEdit>
#include <QPainter>

ListDelegate::ListDelegate(QObject *parent) : QStyledItemDelegate(parent)
{
}

QWidget *ListDelegate::createEditor(QWidget *parent, const QStyleOptionViewItem &,
                                    const QModelIndex &index) const
{
    qDebug() << "[EDITOR] createEditor" << index.row();
    return new QLineEdit(parent);
}

void ListDelegate::setEditorData(QWidget *editor, const QModelIndex &index) const
{
    if (auto *field = qobject_cast<QLineEdit *>(editor)) {
        field->setText(index.data(Qt::EditRole).toString());
        field->selectAll();
        qDebug() << "[EDITOR] setEditorData" << index.row() << field->text();
    }
}

void ListDelegate::setModelData(QWidget *editor, QAbstractItemModel *model,
                                const QModelIndex &index) const
{
    if (auto *field = qobject_cast<QLineEdit *>(editor)) {
        const QString text = field->text().trimmed();
        const bool saved = !text.isEmpty() && model->setData(index, text, Qt::EditRole);
        qDebug() << "[EDITOR] setModelData" << index.row() << "saved:" << saved;
    }
}

void ListDelegate::updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option,
                                        const QModelIndex &) const
{
    editor->setGeometry(option.rect);
}

void ListDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                         const QModelIndex &index) const
{
    constexpr int markerWidth = 18;
    auto textOption = option;
    textOption.rect.adjust(markerWidth, 0, 0, 0);
    const bool selected = option.state.testFlag(QStyle::State_Selected);

    painter->save();
    painter->setClipRect(option.rect, Qt::IntersectClip);
    if (selected)
        painter->fillRect(option.rect, option.palette.highlight());
    QStyledItemDelegate::paint(painter, textOption, index);

    painter->setPen(Qt::NoPen);
    painter->setBrush(selected ? option.palette.highlightedText() : QBrush(QColor("#258b56")));
    painter->setRenderHint(QPainter::Antialiasing);
    painter->drawEllipse(QPointF(option.rect.left() + markerWidth / 2.0, option.rect.center().y()), 3, 3);
    painter->setRenderHint(QPainter::Antialiasing, false);
    painter->setBrush(Qt::NoBrush);
    painter->setPen(option.palette.color(QPalette::Mid));
    painter->drawRect(option.rect.adjusted(0, 0, -1, -1));
    painter->restore();

    qDebug() << "[PAINT] row:" << index.row();
}
