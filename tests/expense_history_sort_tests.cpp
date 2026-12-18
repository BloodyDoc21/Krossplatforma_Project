#include "expensehistoryproxy.h"
#include "expensetracker.h"

#include <QAbstractItemModelTester>
#include <QDir>
#include <QItemSelectionModel>
#include <QTemporaryDir>
#include <QtTest>

// Сортировка проверяется на временной базе: ни одной записи пользователя не меняем.
class ExpenseHistorySortTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("EXPENSE_TRACKER_DATA_DIR", m_dir.path().toUtf8());
        QVERIFY(QDir::setCurrent(m_dir.path()));
    }
    void cleanupTestCase() { QVERIFY(QDir::setCurrent(m_originalDir)); }

    // Даты и суммы специально выбраны так, чтобы строковый порядок дал другой ответ.
    void sortAndModifyFilteredSelection()
    {
        ExpenseTracker tracker(m_dir.filePath("sort.sqlite"));
        ExpenseHistoryProxy proxy(tracker);
        QAbstractItemModelTester tableTest(proxy.sourceModel(),
            QAbstractItemModelTester::FailureReportingMode::QtTest);
        QAbstractItemModelTester proxyTest(&proxy,
            QAbstractItemModelTester::FailureReportingMode::QtTest);
        tracker.loadHistory();
        tracker.addExpense("100", "alpha", "Food", "first", QDate(2025, 1, 2));
        tracker.addExpense("9.50", "Zulu", "Food", "second", QDate(2024, 12, 31));
        tracker.addExpense("20", "Bravo", "Bus", "third", QDate(2025, 1, 1));
        QCOMPARE(proxy.columnCount(), int(ExpenseHistoryProxy::ColumnCount));
        const auto titles = [&proxy] {
            QStringList result;
            for (int i = 0; i < proxy.rowCount(); ++i)
                result.append(proxy.index(i, ExpenseHistoryProxy::Title).data().toString());
            return result;
        };
        proxy.sort(ExpenseHistoryProxy::Date, Qt::AscendingOrder);
        QCOMPARE(titles(), QStringList({"Zulu", "Bravo", "alpha"}));
        proxy.sort(ExpenseHistoryProxy::Date, Qt::DescendingOrder);
        QCOMPARE(titles(), QStringList({"alpha", "Bravo", "Zulu"}));
        proxy.sort(ExpenseHistoryProxy::Amount, Qt::AscendingOrder);
        QCOMPARE(titles(), QStringList({"Zulu", "Bravo", "alpha"}));
        proxy.sort(ExpenseHistoryProxy::Amount, Qt::DescendingOrder);
        QCOMPARE(titles(), QStringList({"alpha", "Bravo", "Zulu"}));
        proxy.sort(ExpenseHistoryProxy::Title, Qt::AscendingOrder);
        QCOMPARE(titles(), QStringList({"alpha", "Bravo", "Zulu"}));
        proxy.sort(ExpenseHistoryProxy::Category, Qt::AscendingOrder);
        QCOMPARE(titles().first(), QString("Bravo"));
        proxy.setCriteria("second", {});
        QCOMPARE(titles(), QStringList({"Zulu"}));

        proxy.setCriteria({}, "Food");
        proxy.sort(ExpenseHistoryProxy::Amount, Qt::AscendingOrder);
        QCOMPARE(titles(), QStringList({"Zulu", "alpha"}));
        QItemSelectionModel selection(&proxy);
        selection.select(proxy.index(0, ExpenseHistoryProxy::Amount),
                         QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        const auto expenseIndex = [&] { return proxy.expenseIndex(selection.selectedRows().value(0)); };
        const QPersistentModelIndex target(expenseIndex());
        QCOMPARE(target.row(), 1);
        QVERIFY(tracker.updateExpense(target, "150", "Zulu", "Food", "edited", QDate(2024, 12, 31)));
        QCOMPARE(titles(), QStringList({"alpha", "Zulu"}));
        QCOMPARE(proxy.visibleIndex(target).row(), 1);
        QCOMPARE(expenseIndex(), QModelIndex(target));
        QVERIFY(tracker.removeRow(expenseIndex().row()));
        QCOMPARE(titles(), QStringList({"alpha"}));
        QVERIFY(!target.isValid());
        QCOMPARE(tracker.expenses().at(0).title, QString("alpha"));
        QCOMPARE(tracker.expenses().at(1).title, QString("Bravo"));
        QCOMPARE(tracker.total(), qint64(12000));
        QVERIFY(!proxy.visibleIndex(tracker.index(1, 0)).isValid());
        proxy.setCriteria({}, {});
        QCOMPARE(titles(), QStringList({"Bravo", "alpha"}));
    }

private:
    QString m_originalDir = QDir::currentPath();
    QTemporaryDir m_dir;
};

QTEST_GUILESS_MAIN(ExpenseHistorySortTests)
#include "expense_history_sort_tests.moc"
