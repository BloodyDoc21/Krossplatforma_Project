#include "expenselist.h"

#include <QDebug>
#include <QItemSelectionModel>
#include <QMouseEvent>
#include <QRandomGenerator>

ExpenseList::ExpenseList(QAbstractItemModel *model, QWidget *parent) : QListView(parent)
{
    setObjectName(QStringLiteral("expenses"));
    setModel(model);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setEditTriggers(QAbstractItemView::DoubleClicked);
    connect(selectionModel(), &QItemSelectionModel::currentChanged,
            this, &ExpenseList::announceSelection);
    connect(model, &QAbstractItemModel::modelReset, this, &ExpenseList::announceSelection);
    connect(model, &QAbstractItemModel::dataChanged, this,
            [this](const QModelIndex &first, const QModelIndex &last) {
        const int row = currentRow();
        if (row >= first.row() && row <= last.row())
            announceSelection();
    });
    qDebug() << "[CREATE]" << objectName();
}

ExpenseList::~ExpenseList()
{
    qDebug() << "[DESTROY]" << objectName();
}

int ExpenseList::currentRow() const
{
    return currentIndex().row();
}

int ExpenseList::count() const
{
    return model()->rowCount();
}

void ExpenseList::announceSelection()
{
    emit expenseSelected(currentIndex().data().toString());
}

void ExpenseList::selectExpense(int row)
{
    if (state() == EditingState || row < 0 || row >= count())
        return;

    const auto index = model()->index(row, 0);
    if (index == currentIndex()) {
        restoreHighlight();
        announceSelection();
    } else {
        setCurrentIndex(index);
    }
    scrollTo(index);
}

void ExpenseList::nextExpense()
{
    if (count() > 0)
        selectExpense((currentRow() + 1) % count());
}

void ExpenseList::randomExpense()
{
    if (count() > 1) {
        // При наличии выбора пропускаем текущую строку, чтобы смена была видна.
        const int row = currentRow();
        const int pick = QRandomGenerator::global()->bounded(count() - (row >= 0));
        selectExpense(pick + (row >= 0 && pick >= row));
    } else if (count() == 1) {
        selectExpense(0);
    }
}

void ExpenseList::blinkHighlight()
{
    if (state() == EditingState)
        return;

    if (currentIndex().isValid())
        selectionModel()->select(currentIndex(), QItemSelectionModel::Toggle);
    else if (count() > 0)
        selectExpense(0);
}

void ExpenseList::restoreHighlight()
{
    if (currentIndex().isValid())
        selectionModel()->select(currentIndex(), QItemSelectionModel::ClearAndSelect);
}

void ExpenseList::mousePressEvent(QMouseEvent *event)
{
    const auto button = event->button();
    if (count() == 0 || state() == EditingState
        || (button != Qt::LeftButton && button != Qt::RightButton)) {
        QListView::mousePressEvent(event);
        return;
    }

    if (button == Qt::LeftButton)
        nextExpense();
    else
        selectExpense(currentRow() <= 0 ? count() - 1 : currentRow() - 1);
    qDebug() << "[MOUSE]" << button << "row:" << currentRow();
    event->accept();
}

void ExpenseList::mouseDoubleClickEvent(QMouseEvent *event)
{
    // Одиночный клик листает список, двойной редактирует строку под курсором.
    const auto index = indexAt(event->position().toPoint());
    if (event->button() == Qt::LeftButton && index.isValid()) {
        setCurrentIndex(index);
        edit(index);
        event->accept();
        return;
    }
    QListView::mouseDoubleClickEvent(event);
}
