#include "expensetracker.h"
#include "expensexml.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <limits>

namespace {
const QDate date(2024, 2, 29);

bool writeFixture(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(contents) == contents.size() && file.flush();
}

QByteArray readFixture(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QString execSql(const QString &path, const QString &statement)
{
    const auto connection = QUuid::createUuid().toString();
    QString error;
    {
        auto database = QSqlDatabase::addDatabase("QSQLITE", connection);
        database.setDatabaseName(path);
        if (!database.open()) {
            error = database.lastError().text();
        } else {
            QSqlQuery query(database);
            if (!query.exec(statement))
                error = query.lastError().text();
        }
    }
    QSqlDatabase::removeDatabase(connection);
    return error;
}

QJsonObject jsonExpense(const QString &title, const QString &category = {}, const QString &note = {})
{
    return {{"kopecks", 42}, {"title", title}, {"category", category}, {"note", note}};
}

QByteArray wrapXml(const QByteArray &records)
{
    return "<expenses version=\"1\">" + records + "</expenses>";
}

QByteArray expenseXml(const QByteArray &value = "125", const QByteArray &isoDate = "2024-02-29")
{
    return "<expense kopecks=\"" + value + "\" date=\"" + isoDate
        + "\"><title>Tea</title><category>Food</category><note>Test</note></expense>";
}
}

// Проверяет операции с расходами, восстановление из SQLite и обмен файлами на временных данных.
class ExpenseTrackerTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY2(QSqlDatabase::isDriverAvailable("QSQLITE"),
                 "The Qt SQLite driver (QSQLITE) must be installed.");
        QVERIFY(workingDir_.isValid());
        // Migration looks for a legacy history.txt in the process working directory.
        QVERIFY(QDir::setCurrent(workingDir_.path()));
    }

    void cleanupTestCase()
    {
        QVERIFY(QDir::setCurrent(originalDir_));
    }

    void crudAndPersistence()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto dbPath = dir.filePath("expenses.sqlite");
        {
            ExpenseTracker tracker(dbPath);
            QSignalSpy inserted(&tracker, &QAbstractItemModel::rowsInserted);
            QSignalSpy removed(&tracker, &QAbstractItemModel::rowsRemoved);
            QSignalSpy changed(&tracker, &QAbstractItemModel::dataChanged);

            tracker.loadHistory();
            QCOMPARE(tracker.rowCount(), 0);
            tracker.addExpense(" 12,3 ", QStringLiteral("  Кофе  "),
                               QStringLiteral(" Еда "), QStringLiteral(" <b>текст</b>\nстрока "), date);
            tracker.addExpense("0.07", QStringLiteral("Проезд"), {}, {}, date.addDays(1));
            QCOMPARE(inserted.count(), 2);
            QCOMPARE(tracker.rowCount(), 2);
            QCOMPARE(tracker.total(), qint64(1237));
            const auto coffee = tracker.index(0, 0);
            QVERIFY((tracker.expenses().at(0) == Expense{
                1230, QStringLiteral("Кофе"), QStringLiteral("Еда"),
                QStringLiteral("<b>текст</b>\nстрока"), date}));
            QCOMPARE(coffee.data(Qt::ToolTipRole).toString(),
                     QStringLiteral("<qt>&lt;b&gt;текст&lt;/b&gt;<br>строка</qt>"));

            QVERIFY(tracker.updateExpense(coffee, "12.34", "Coffee", "Food", "Note", date));
            QVERIFY(tracker.setData(coffee, " Edited ", Qt::EditRole));
            QCOMPARE(coffee.data(Qt::EditRole).toString(), QStringLiteral("Edited"));
            QCOMPARE(changed.count(), 2);
            QCOMPARE(tracker.total(), qint64(1241));
            QVERIFY(!tracker.removeRows(0, 3));
            QVERIFY(tracker.removeRows(1, 1));
            QCOMPARE(removed.count(), 1);
            QCOMPARE(tracker.rowCount(), 1);
            QCOMPARE(tracker.total(), qint64(1234));
        }
        {
            ExpenseTracker reopened(dbPath);
            reopened.loadHistory();
            QVERIFY((reopened.expenses() == QList<Expense>{{1234, "Edited", "Food", "Note", date}}));
            QCOMPARE(reopened.total(), qint64(1234));
            QVERIFY(reopened.clearExpenses());
            QCOMPARE(reopened.total(), qint64(0));
        }
        ExpenseTracker empty(dbPath);
        empty.loadHistory();
        QCOMPARE(empty.rowCount(), 0);
        QCOMPARE(empty.total(), qint64(0));
    }

    void validationDoesNotModifyHistory_data()
    {
        QTest::addColumn<QString>("amount");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("category");
        QTest::addColumn<QString>("note");
        QTest::addColumn<QDate>("expenseDate");

        const auto add = [](const char *name, const QString &amount, const QString &title,
                            const QString &category = {}, const QString &note = {},
                            const QDate &expenseDate = date) {
            QTest::newRow(name) << amount << title << category << note << expenseDate;
        };
        add("zero", "0,00", "Test");
        add("negative", "-1", "Test");
        add("fractional-kopeck", "1.001", "Test");
        add("scientific-notation", "1e2", "Test");
        add("overflow", "92233720368547758.08", "Test");
        add("overflow-after-summing", "92233720368547758.07", "Test");
        add("blank-title", "1", " \t ");
        add("long-title", "1", QString(MAX_EXPENSE_TITLE + 1, u'a'));
        add("long-category", "1", "Test", QString(MAX_EXPENSE_CATEGORY + 1, u'a'));
        add("long-note", "1", "Test", "", QString(MAX_EXPENSE_NOTE + 1, u'a'));
        add("forbidden-xml-character", "1", "Test", "", QString(1, QChar(1)));
        add("invalid-date", "1", "Test", "", "", QDate(2023, 2, 29));
        add("out-of-range-year", "1", "Test", "", "", QDate(10000, 1, 1));
        add("negative-year", "1", "Test", "", "", QDate(-1, 1, 1));
    }

    void validationDoesNotModifyHistory()
    {
        QFETCH(QString, amount);
        QFETCH(QString, title);
        QFETCH(QString, category);
        QFETCH(QString, note);
        QFETCH(QDate, expenseDate);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("expenses.sqlite");
        ExpenseTracker tracker(path);
        tracker.addExpense("0.01", "Baseline", {}, {}, date);
        const auto baseline = tracker.expenses();
        QCOMPARE(baseline.size(), qsizetype(1));

        QSignalSpy errors(&tracker, &ExpenseTracker::errorOccurred);
        QSignalSpy inserted(&tracker, &QAbstractItemModel::rowsInserted);
        tracker.addExpense(amount, title, category, note, expenseDate);
        QCOMPARE(errors.count(), 1);
        QCOMPARE(inserted.count(), 0);
        QCOMPARE(tracker.total(), qint64(1));
        QVERIFY(tracker.expenses() == baseline);

        ExpenseTracker reopened(path);
        reopened.loadHistory();
        QVERIFY(reopened.expenses() == baseline);
    }

    void exactMaximumAmount()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("expenses.sqlite");
        ExpenseTracker tracker(path);
        tracker.addExpense("92233720368547758.07", "Maximum", {}, {}, date);
        QCOMPARE(tracker.total(), std::numeric_limits<qint64>::max());
        const auto json = dir.filePath("maximum.json");
        QVERIFY(tracker.exportJson(json));
        ExpenseTracker imported(dir.filePath("imported.sqlite"));
        QVERIFY(imported.importJson(json));
        QCOMPARE(imported.total(), std::numeric_limits<qint64>::max());
        QVERIFY(imported.expenses() == tracker.expenses());
    }

    // SQL-триггер намеренно срывает вставку; повторное открытие проверяет откат на диске, а не только в памяти.
    void failedWriteRollsBack()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("expenses.sqlite");
        ExpenseTracker tracker(path);
        tracker.addExpense("7.50", "Baseline", {}, {}, date);
        const auto baseline = tracker.expenses();
        QCOMPARE(baseline.size(), qsizetype(1));
        const auto error = execSql(path, QStringLiteral(
            "CREATE TRIGGER reject_test_insert BEFORE INSERT ON expenses "
            "WHEN NEW.title = 'Rejected' BEGIN SELECT RAISE(ABORT, 'test write failure'); END"));
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QSignalSpy errors(&tracker, &ExpenseTracker::errorOccurred);
        QSignalSpy inserted(&tracker, &QAbstractItemModel::rowsInserted);

        tracker.addExpense("1", "Rejected", {}, {}, date);
        QCOMPARE(errors.count(), 1);
        QCOMPARE(inserted.count(), 0);
        QCOMPARE(tracker.total(), qint64(750));
        QVERIFY(tracker.expenses() == baseline);
        ExpenseTracker reopened(path);
        reopened.loadHistory();
        QVERIFY(reopened.expenses() == baseline);
    }

    // Вторая модель удаляет строку; первая не должна изменить расход, занявший тот же номер.
    void sharedDatabaseRejectsStaleRow()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("expenses.sqlite");
        ExpenseTracker first(path), second(path);
        first.addExpense("1", "First", {}, {}, date);
        first.addExpense("2", "Second", {}, {}, date);
        second.loadHistory();
        const auto staleIndex = first.index(0, 0);
        QVERIFY(staleIndex.isValid());
        QCOMPARE(staleIndex.data(Qt::EditRole).toString(), QStringLiteral("First"));
        QVERIFY(second.removeRows(0, 1));

        QSignalSpy errors(&first, &ExpenseTracker::errorOccurred);
        QVERIFY(!first.updateExpense(staleIndex, "10", "Wrong target", {}, {}, date));
        QCOMPARE(errors.count(), 1);
        QCOMPARE(first.rowCount(), 1);
        QCOMPARE(first.total(), qint64(200));
        QCOMPARE(first.index(0, 0).data(Qt::EditRole).toString(), QStringLiteral("Second"));
        second.loadHistory();
        QVERIFY(first.expenses() == second.expenses());
    }

    void lockFailureDoesNotModifyHistory()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("expenses.sqlite");
        ExpenseTracker tracker(path);
        tracker.addExpense("2", "Baseline", {}, {}, date);
        QLockFile lock(path + ".lock");
        QVERIFY(lock.tryLock(0));
        QSignalSpy errors(&tracker, &ExpenseTracker::errorOccurred);
        tracker.addExpense("3", "Locked out", {}, {}, date);
        QCOMPARE(errors.count(), 1);
        QCOMPARE(tracker.rowCount(), 1);
        QCOMPARE(tracker.total(), qint64(200));
        lock.unlock();
        tracker.addExpense("3", "After unlock", {}, {}, date);
        QCOMPARE(tracker.total(), qint64(500));
    }

    void legacyJsonMigratesOnlyOnce()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto db = dir.filePath("expenses.sqlite");
        const auto legacy = dir.filePath("history.json");
        QVERIFY(writeFixture(legacy, R"([{"kopecks":17,"title":"Legacy"}])"));
        {
            ExpenseTracker tracker(db);
            tracker.loadHistory();
            QCOMPARE(tracker.rowCount(), 1);
            QCOMPARE(tracker.total(), qint64(17));
            QVERIFY(!tracker.expenses().constFirst().date.isValid());
            tracker.addExpense("1.11", "New", {}, {}, date);
            QCOMPARE(tracker.total(), qint64(128));
        }
        QVERIFY(writeFixture(legacy, R"([{"kopecks":99,"title":"Changed source"}])"));
        ExpenseTracker reopened(db);
        reopened.loadHistory();
        QCOMPARE(reopened.rowCount(), 2);
        QCOMPARE(reopened.total(), qint64(128));
        QCOMPARE(reopened.expenses().constFirst().title, QStringLiteral("Legacy"));
        QCOMPARE(reopened.expenses().constLast().date, date);
    }

    void isolatedProfileDoesNotMigrateWorkingDirectory()
    {
        QTemporaryDir isolated;
        QVERIFY(isolated.isValid());
        const auto previous = qgetenv("EXPENSE_TRACKER_DATA_DIR");
        const auto restore = qScopeGuard([&previous] {
            if (previous.isNull())
                qunsetenv("EXPENSE_TRACKER_DATA_DIR");
            else
                qputenv("EXPENSE_TRACKER_DATA_DIR", previous);
        });
        QVERIFY(qputenv("EXPENSE_TRACKER_DATA_DIR", isolated.path().toLocal8Bit()));

        const auto stray = workingDir_.filePath("history.txt");
        const auto cleanup = qScopeGuard([&stray] { QFile::remove(stray); });
        QVERIFY(writeFixture(stray, R"([{"kopecks":17,"title":"Other profile"}])"));
        const auto db = defaultHistoryPath();
        ExpenseTracker tracker(db);
        tracker.loadHistory();
        QCOMPARE(tracker.rowCount(), 0);

        QTemporaryDir legacyProfile;
        QVERIFY(legacyProfile.isValid());
        QVERIFY(qputenv("EXPENSE_TRACKER_DATA_DIR", legacyProfile.path().toLocal8Bit()));
        QVERIFY(writeFixture(legacyProfile.filePath("history.txt"),
                             R"([{"kopecks":31,"title":"Same profile"}])"));
        ExpenseTracker legacy(defaultHistoryPath());
        legacy.loadHistory();
        QCOMPARE(legacy.rowCount(), 1);
        QCOMPARE(legacy.total(), qint64(31));
        QCOMPARE(legacy.expenses().constFirst().title, QStringLiteral("Same profile"));
    }

    void invalidJsonLeavesHistoryUntouched_data()
    {
        QTest::addColumn<QByteArray>("invalidRow");
        const auto textRow = [](const char *name, const QJsonObject &row) {
            QTest::newRow(name) << QJsonDocument(row).toJson(QJsonDocument::Compact);
        };
        textRow("long-title", jsonExpense(QString(MAX_EXPENSE_TITLE + 1, u't')));
        textRow("long-category", jsonExpense("Title", QString(MAX_EXPENSE_CATEGORY + 1, u'c')));
        textRow("long-note", jsonExpense("Title", {}, QString(MAX_EXPENSE_NOTE + 1, u'n')));
        textRow("forbidden-xml-character", jsonExpense("Title", {}, QString(1, QChar(1))));
        QTest::newRow("non-object") << QByteArray("null");
        QTest::newRow("invalid-date") << QByteArray(R"({"kopecks":42,"title":"Invalid","date":"2023-02-29"})");
        QTest::newRow("non-string-date") << QByteArray(R"({"kopecks":42,"title":"Invalid","date":20240229})");
        QTest::newRow("non-string-category") << QByteArray(R"({"kopecks":42,"title":"Invalid","category":false})");
        QTest::newRow("non-string-note") << QByteArray(R"({"kopecks":42,"title":"Invalid","note":[]})");
        QTest::newRow("zero") << QByteArray(R"({"kopecks":0,"title":"Invalid"})");
        QTest::newRow("aggregate-overflow") << QByteArray(R"({"kopecks":9223372036854775807,"title":"Invalid"})");
    }

    void invalidJsonLeavesHistoryUntouched()
    {
        QFETCH(QByteArray, invalidRow);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto db = dir.filePath("expenses.sqlite");
        const auto source = dir.filePath("invalid.json");
        const QByteArray contents = QByteArray(R"([{"kopecks":9,"title":"Valid"},)") + invalidRow + ']';
        QVERIFY(writeFixture(source, contents));
        ExpenseTracker tracker(db);
        tracker.addExpense("2", "Existing", {}, {}, date);
        const auto original = tracker.expenses();
        QSignalSpy errors(&tracker, &ExpenseTracker::errorOccurred);

        QVERIFY(!tracker.importJson(source));
        QCOMPARE(errors.count(), 1);
        QCOMPARE(tracker.total(), qint64(200));
        QVERIFY(tracker.expenses() == original);
        ExpenseTracker reopened(db);
        reopened.loadHistory();
        QVERIFY(reopened.expenses() == original);
    }

    void jsonXmlRoundTripAtFieldLimits()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto json = dir.filePath("limits.json");
        const auto xml = dir.filePath("limits.xml");
        const QString title(MAX_EXPENSE_TITLE, u'т');
        const QString category(MAX_EXPENSE_CATEGORY, u'к');
        QString note = QStringLiteral("🌿<&>\r\n\t");
        note += QString(MAX_EXPENSE_NOTE - note.size(), u'н');
        const QList<Expense> expected{{42, title, category, note, {}}};
        const QJsonArray rows{jsonExpense(title, category, note)};

        QVERIFY(writeFixture(json, QJsonDocument(rows).toJson()));
        ExpenseTracker source(dir.filePath("source.sqlite"));
        QVERIFY(source.importJson(json));
        QVERIFY(source.expenses() == expected);
        QVERIFY(source.exportXml(xml));
        QList<Expense> parsed;
        qint64 total = 0;
        QString error;
        QVERIFY2(readExpenseXml(xml, parsed, total, error), qPrintable(error));
        QVERIFY(parsed == expected);
        QCOMPARE(total, qint64(42));
        const auto db = dir.filePath("target.sqlite");
        ExpenseTracker target(db);
        QVERIFY(target.replaceFromXml(parsed, total, {}));
        ExpenseTracker reopened(db);
        reopened.loadHistory();
        QVERIFY(reopened.expenses() == expected);
    }

    // Между выбором файла и подтверждением вторая копия добавляет расход; импорт не должен его затереть.
    void jsonImportRejectsAStaleConfirmation()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto db = dir.filePath("expenses.sqlite");
        const auto source = dir.filePath("replacement.json");
        QVERIFY(writeFixture(source, R"([{"kopecks":9,"title":"Replacement","date":""}])"));
        ExpenseTracker tracker(db), second(db);
        tracker.addExpense("2", "Existing", {}, {}, date);
        const auto beforeChange = tracker.expenses();
        second.addExpense("3", "Other instance", {}, {}, date);
        QSignalSpy errors(&tracker, &ExpenseTracker::errorOccurred);

        QVERIFY(!tracker.importJson(source, beforeChange));
        QCOMPARE(errors.count(), 1);
        QCOMPARE(tracker.total(), qint64(500));
        QVERIFY(tracker.expenses() == second.expenses());
        QVERIFY(tracker.importJson(source, tracker.expenses()));
        QCOMPARE(tracker.total(), qint64(9));
        QVERIFY(tracker.expenses().constFirst().date.isNull());
        second.loadHistory();
        QVERIFY(second.expenses() == tracker.expenses());
    }

    void exportRejectsDatabaseAlias()
    {
#ifdef Q_OS_WIN
        QSKIP("QFile::link creates a shortcut on Windows, not a file symlink.");
#else
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto db = dir.filePath("expenses.sqlite");
        ExpenseTracker tracker(db);
        tracker.addExpense("1", "Keep this", {}, {}, date);
        const auto alias = dir.filePath("database-alias.json");
        QVERIFY(QFile::link(db, alias));
        QVERIFY(!tracker.exportJson(db));
        QVERIFY(!tracker.exportJson(alias));
        QVERIFY(!tracker.exportXml(alias));
        ExpenseTracker reopened(db);
        reopened.loadHistory();
        QCOMPARE(reopened.rowCount(), 1);
        QCOMPARE(reopened.total(), qint64(100));
#endif
    }

    void xmlRoundTripAndConfirmedReplace()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto xml = dir.filePath("roundtrip.xml");
        const QList<Expense> expected{
            {105, QStringLiteral("Чай & <мёд> 🐱"), QStringLiteral("Еда"),
             QStringLiteral("Первая\r\nВторая строка"), date},
            {211, "Legacy", {}, {}, {}}
        };
        QString error;
        QVERIFY2(writeExpenseXml(xml, expected, error), qPrintable(error));
        QList<Expense> parsed;
        qint64 total = 0;
        QVERIFY2(readExpenseXml(xml, parsed, total, error), qPrintable(error));
        QVERIFY(parsed == expected);
        QCOMPARE(total, qint64(316));

        const auto db = dir.filePath("expenses.sqlite");
        ExpenseTracker tracker(db), second(db);
        tracker.addExpense("5", "Old history", {}, {}, date);
        const auto beforeChange = tracker.expenses();
        second.addExpense("6", "Other instance", {}, {}, date);
        QVERIFY(!tracker.replaceFromXml(parsed, total, beforeChange));
        QCOMPARE(tracker.total(), qint64(1100));
        QCOMPARE(tracker.rowCount(), 2);

        const auto confirmedHistory = tracker.expenses();
        QVERIFY(!tracker.replaceFromXml(parsed, total + 1, confirmedHistory));
        QCOMPARE(tracker.total(), qint64(1100));
        QVERIFY(tracker.expenses() == confirmedHistory);
        QVERIFY(tracker.replaceFromXml(parsed, total, confirmedHistory));
        QCOMPARE(tracker.total(), total);
        QVERIFY(tracker.expenses() == expected);
        QVERIFY(!tracker.exportXml(db));
        const auto exportPath = dir.filePath("export.xml");
        QVERIFY(tracker.exportXml(exportPath));
        QVERIFY2(readExpenseXml(exportPath, parsed, total, error), qPrintable(error));
        QVERIFY(parsed == expected);
        second.loadHistory();
        QVERIFY(second.expenses() == expected);
    }

    void rejectedXmlKeepsCallerState_data()
    {
        QTest::addColumn<QByteArray>("document");
        QTest::newRow("wrong-version") << QByteArray("<expenses version=\"2\"/>");
        QTest::newRow("truncated") << QByteArray("<expenses version=\"1\">") + expenseXml();
        QTest::newRow("duplicate-field") << wrapXml(
            "<expense kopecks=\"1\" date=\"\"><title>A</title><title>B</title><category/><note/></expense>");
        QTest::newRow("missing-field") << wrapXml(
            "<expense kopecks=\"1\" date=\"\"><title>A</title><note/></expense>");
        QTest::newRow("invalid-date") << wrapXml(expenseXml("125", "2023-02-29"));
        QTest::newRow("noncanonical-date") << wrapXml(expenseXml("125", "2024-2-29"));
        QTest::newRow("zero-kopecks") << wrapXml(expenseXml("0"));
        QTest::newRow("aggregate-overflow") << wrapXml(expenseXml("9223372036854775807") + expenseXml());
        QTest::newRow("oversized-note") << wrapXml(
            "<expense kopecks=\"1\" date=\"\"><title>A</title><category/><note>"
            + QByteArray(MAX_EXPENSE_NOTE + 1, 'a') + "</note></expense>");
        QTest::newRow("dtd") << QByteArray("<!DOCTYPE expenses>") + wrapXml(expenseXml());
        QTest::newRow("trailing-content") << wrapXml(expenseXml()) + "<extra/>";
    }

    void rejectedXmlKeepsCallerState()
    {
        QFETCH(QByteArray, document);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto xml = dir.filePath("invalid.xml");
        QVERIFY(writeFixture(xml, document));
        const QList<Expense> initial{{999, "Sentinel", {}, {}, date}};
        auto parsed = initial;
        qint64 total = 999;
        QString error;
        QVERIFY(!readExpenseXml(xml, parsed, total, error));
        QVERIFY(!error.isEmpty());
        QVERIFY(parsed == initial);
        QCOMPARE(total, qint64(999));
    }

    void invalidXmlExportPreservesDestination()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("existing.xml");
        const QByteArray sentinel("previous contents");
        QVERIFY(writeFixture(path, sentinel));
        QString error;
        QVERIFY(!writeExpenseXml(path, {{0, "Invalid", {}, {}, date}}, error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(readFixture(path), sentinel);
    }

private:
    const QString originalDir_ = QDir::currentPath();
    QTemporaryDir workingDir_;
};

QTEST_GUILESS_MAIN(ExpenseTrackerTests)
#include "expense_tracker_tests.moc"
