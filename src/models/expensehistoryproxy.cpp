#include "expensehistoryproxy.h"
#include "expensetracker.h"

#include <QAbstractTableModel>

namespace {
constexpr int SORT_VALUE = Qt::UserRole + 1;

// Представляет тот же список расходов как таблицу, не копируя записи.
class ExpenseHistoryTable final : public QAbstractTableModel
{
public:
    ExpenseHistoryTable(ExpenseTracker &tracker, QObject *parent)
        : QAbstractTableModel(parent), m_tracker(tracker)
    {
        // Начало и конец изменения передаются отдельно: выбор остаётся привязан к записи.
        connect(&tracker, &QAbstractItemModel::rowsAboutToBeInserted, this,
                [this](const QModelIndex &, int first, int last) { beginInsertRows({}, first, last); });
        connect(&tracker, &QAbstractItemModel::rowsInserted, this, [this] { endInsertRows(); });
        connect(&tracker, &QAbstractItemModel::rowsAboutToBeRemoved, this,
                [this](const QModelIndex &, int first, int last) { beginRemoveRows({}, first, last); });
        connect(&tracker, &QAbstractItemModel::rowsRemoved, this, [this] { endRemoveRows(); });
        connect(&tracker, &QAbstractItemModel::modelAboutToBeReset, this, [this] { beginResetModel(); });
        connect(&tracker, &QAbstractItemModel::modelReset, this, [this] { endResetModel(); });
        connect(&tracker, &QAbstractItemModel::dataChanged, this,
                [this](const QModelIndex &first, const QModelIndex &last) {
                    emit dataChanged(index(first.row(), 0),
                                     index(last.row(), ExpenseHistoryProxy::ColumnCount - 1));
                });
    }

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : m_tracker.rowCount();
    }

    int columnCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : ExpenseHistoryProxy::ColumnCount;
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if (role != Qt::DisplayRole || orientation != Qt::Horizontal)
            return QAbstractTableModel::headerData(section, orientation, role);
        switch (section) {
        case ExpenseHistoryProxy::Date: return tr("Дата");
        case ExpenseHistoryProxy::Title: return tr("Название");
        case ExpenseHistoryProxy::Amount: return tr("Сумма");
        case ExpenseHistoryProxy::Category: return tr("Категория");
        default: return {};
        }
    }

    QVariant data(const QModelIndex &cell, int role) const override
    {
        if (!cell.isValid() || cell.model() != this || cell.row() >= rowCount())
            return {};
        if (role == Qt::ToolTipRole)
            return m_tracker.index(cell.row(), 0).data(role);
        if (role == Qt::TextAlignmentRole && cell.column() == ExpenseHistoryProxy::Amount)
            return int(Qt::AlignRight | Qt::AlignVCenter);
        if (role != Qt::DisplayRole && role != SORT_VALUE)
            return {};

        const auto &entry = m_tracker.expenses().at(cell.row());
        // Отформатированные даты и денежные суммы нельзя сравнивать как строки.
        switch (cell.column()) {
        case ExpenseHistoryProxy::Date:
            if (role == SORT_VALUE)
                return entry.date;
            return entry.date.toString(QStringLiteral("dd.MM.yyyy"));
        case ExpenseHistoryProxy::Title: return entry.title;
        case ExpenseHistoryProxy::Amount:
            if (role == SORT_VALUE)
                return entry.kopecks;
            return formatAmount(entry.kopecks);
        case ExpenseHistoryProxy::Category:
            return entry.category.isEmpty() ? tr("Без категории") : entry.category;
        default: return {};
        }
    }

private:
    ExpenseTracker &m_tracker;
};
} // namespace

ExpenseHistoryProxy::ExpenseHistoryProxy(ExpenseTracker &tracker, QObject *parent)
    : QSortFilterProxyModel(parent), m_tracker(tracker)
{
    setSortRole(SORT_VALUE);
    setSortCaseSensitivity(Qt::CaseInsensitive);
    setSourceModel(new ExpenseHistoryTable(tracker, this));
}

void ExpenseHistoryProxy::setCriteria(const QString &query, const QVariant &category)
{
    const QString trimmed = query.trimmed();
    if (m_query == trimmed && m_category == category)
        return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
#endif
    m_query = trimmed;
    m_category = category;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    endFilterChange(Direction::Rows);
#else
    invalidateFilter();
#endif
}

// Сначала отменяем перестановку и фильтрацию, потом берём запись из списка трекера.
QModelIndex ExpenseHistoryProxy::expenseIndex(const QModelIndex &visible) const
{
    if (!visible.isValid() || visible.model() != this)
        return {};
    return m_tracker.index(mapToSource(visible).row(), 0);
}

QModelIndex ExpenseHistoryProxy::visibleIndex(const QModelIndex &expense) const
{
    if (!expense.isValid() || expense.model() != &m_tracker)
        return {};
    return mapFromSource(sourceModel()->index(expense.row(), Date));
}

// Поиск учитывает в том числе комментарий, который не занимает отдельный столбец.
bool ExpenseHistoryProxy::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    if (parent.isValid() || row < 0 || row >= m_tracker.rowCount())
        return false;
    const auto &entry = m_tracker.expenses().at(row);
    if (m_category.isValid() && entry.category != m_category.toString())
        return false;
    if (m_query.isEmpty())
        return true;
    const auto includes = [this](const QString &field) {
        return field.contains(m_query, Qt::CaseInsensitive);
    };
    return includes(entry.title) || includes(entry.category) || includes(entry.note)
        || includes(entry.date.toString(Qt::ISODate))
        || includes(entry.date.toString(QStringLiteral("dd.MM.yyyy")));
}
