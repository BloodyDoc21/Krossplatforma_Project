#include "expensetracker.h"
#include "expenseaudit.h"

#include <QLockFile>
#include <QPersistentModelIndex>

#include <utility>

int ExpenseTracker::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(expenses_.size());
}

QVariant ExpenseTracker::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.model() != this || index.row() >= rowCount())
        return {};

    const auto &expense = expenses_.at(index.row());
    switch (role) {
    case Qt::DisplayRole: {
        QString text = tr("%1 — %2").arg(expense.title, formatAmount(expense.kopecks));
        if (!expense.category.isEmpty())
            text += tr(" · %1").arg(expense.category);
        if (expense.date.isValid())
            text.prepend(expense.date.toString(QStringLiteral("dd.MM.yyyy")) + QStringLiteral(" · "));
        return text;
    }
    case Qt::EditRole:
        return expense.title;
    case Qt::ToolTipRole:
        if (!expense.note.isEmpty()) {
            return QStringLiteral("<qt>%1</qt>").arg(
                expense.note.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>")));
        }
        return {};
    default:
        return {};
    }
}

Qt::ItemFlags ExpenseTracker::flags(const QModelIndex &index) const
{
    auto result = QAbstractListModel::flags(index);
    if (index.isValid())
        result |= Qt::ItemIsEditable;
    return result;
}

bool ExpenseTracker::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (role != Qt::EditRole || !index.isValid() || index.model() != this
        || index.row() >= rowCount()) {
        return false;
    }
    ExpenseAudit audit("update");

    const QString title = value.toString().trimmed();
    if (title.isEmpty() || !validExpenseText(title, MAX_EXPENSE_TITLE)) {
        emit errorOccurred(tr("Введите название допустимой длины без управляющих символов."));
        return false;
    }

    const QPersistentModelIndex guard(index);
    QLockFile lock(historyPath_ + QStringLiteral(".lock"));
    if (!prepareHistory(lock) || !checkUnchanged(guard))
        return false;

    if (expenses_.at(index.row()).title == title)
        return audit.result(true);

    auto updated = expenses_;
    updated[index.row()].title = title;
    if (!saveHistory(updated))
        return false;

    expenses_ = std::move(updated);
    lock.unlock();
    emit dataChanged(index, index, {Qt::DisplayRole, Qt::EditRole});
    return audit.result(true);
}

// После успешной записи обновляем ту же строку модели.
bool ExpenseTracker::updateExpense(const QModelIndex &index, const QString &amount,
                                   const QString &title, const QString &category,
                                   const QString &note, const QDate &date)
{
    if (!index.isValid() || index.model() != this)
        return false;
    ExpenseAudit audit("update");
    const QPersistentModelIndex guard(index);
    QLockFile lock(historyPath_ + QStringLiteral(".lock"));
    if (!prepareHistory(lock) || !checkUnchanged(guard))
        return false;

    const qint64 otherTotal = total_ - expenses_.at(guard.row()).kopecks;
    Expense replacement;
    if (!makeExpense(replacement, amount, title, category, note, date, otherTotal))
        return false;
    auto updated = expenses_;
    updated[guard.row()] = replacement;
    if (!saveHistory(updated))
        return false;
    expenses_ = std::move(updated);
    total_ = otherTotal + replacement.kopecks;
    lock.unlock();
    emit dataChanged(index, index, {Qt::DisplayRole, Qt::EditRole, Qt::ToolTipRole});
    return audit.result(true);
}

bool ExpenseTracker::removeRows(int row, int count, const QModelIndex &parent)
{
    return !parent.isValid() && removeRange(row, count, false);
}

bool ExpenseTracker::clearExpenses()
{
    return removeRange(0, rowCount(), true);
}

bool ExpenseTracker::removeRange(int row, int count, bool reset)
{
    ExpenseAudit audit(reset ? "clear" : "remove");
    if (row < 0 || count <= 0 || count > rowCount() - row)
        return false;

    const QPersistentModelIndex guard(index(row, 0));
    QLockFile lock(historyPath_ + QStringLiteral(".lock"));
    if (!prepareHistory(lock) || !checkUnchanged(guard))
        return false;

    auto updated = expenses_;
    qint64 total = total_;
    for (int i = row; i < row + count; ++i)
        total -= expenses_.at(i).kopecks;
    updated.remove(row, count);
    if (!saveHistory(updated))
        return false;

    if (reset) {
        replaceHistory(std::move(updated), total);
    } else {
        beginRemoveRows({}, row, row + count - 1);
        expenses_ = std::move(updated);
        total_ = total;
        endRemoveRows();
    }
    return audit.result(true);
}

bool ExpenseTracker::checkUnchanged(const QPersistentModelIndex &guard)
{
    // Если другая копия изменила историю, прежняя строка может означать другой расход.
    if (guard.isValid())
        return true;
    emit errorOccurred(tr("История изменилась. Выберите расход заново."));
    return false;
}
