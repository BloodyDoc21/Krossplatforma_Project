/************************************************************************
 * Модель сортировки и фильтрации таблицы расходов.
 ***********************************************************************/
#pragma once

#include <QSortFilterProxyModel>

class ExpenseTracker;

// Сортирует и фильтрует историю для окна, не меняя порядка записей в базе.
class ExpenseHistoryProxy final : public QSortFilterProxyModel
{
public:
    enum Column { Date, Title, Amount, Category, ColumnCount };
    explicit ExpenseHistoryProxy(ExpenseTracker &tracker, QObject *parent = nullptr);
    void setCriteria(const QString &query, const QVariant &category);

    // Для операций записи нужен индекс исходной записи, а не номер строки таблицы.
    QModelIndex expenseIndex(const QModelIndex &visible) const;
    QModelIndex visibleIndex(const QModelIndex &expense) const;

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;

private:
    ExpenseTracker &m_tracker;
    QString m_query;
    QVariant m_category;
};
