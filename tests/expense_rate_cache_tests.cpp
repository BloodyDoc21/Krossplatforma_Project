#include "ratesdialog.h"

#include <QApplication>
#include <QDateTime>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLocale>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

namespace {
QByteArray cacheData(const QDateTime &fetched, int version = 1)
{
    return QJsonDocument(QJsonObject{
        {"version", version},
        {"published", fetched.addSecs(-60).toString(Qt::ISODate)},
        {"fetched", fetched.toString(Qt::ISODate)},
        {"rubPerUnit", QJsonObject{{"USD", 100.0}, {"EUR", 125.0}}}
    }).toJson();
}

bool writeFixture(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(contents) == contents.size() && file.flush();
}

// Значения, прочитанные тестом из окна курсов после локального пересчёта.
struct DialogState {
    bool found = false;
    QString info;
    QStringList currencies;
    QStringList converted;
};

DialogState openAndReadRates()
{
    DialogState state;
    // Открываем настоящий модальный диалог. Проверяем только локальный расчёт и не нажимаем кнопку обновления курсов.
    QTimer::singleShot(0, qApp, [&state] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        auto *table = dialog->findChild<QTableWidget *>();
        auto *amount = dialog->findChild<QDoubleSpinBox *>();
        auto *info = dialog->findChild<QLabel *>(QStringLiteral("ratesInfo"));
        if (table && amount && info) {
            state.found = true;
            amount->setValue(500);
            state.info = info->text();
            for (int row = 0; row < table->rowCount(); ++row) {
                if (table->item(row, 0) && table->item(row, 2)) {
                    state.currencies.append(table->item(row, 0)->text());
                    state.converted.append(table->item(row, 2)->text());
                }
            }
        }
        dialog->reject();
    });
    showExpenseRates(nullptr);
    return state;
}
}

// Проверяет окно курсов на временном кэше, не обращаясь к сетевому сервису.
class RateCacheTests : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        QVERIFY(tempData_.isValid());
        // Уникальное имя приложения также изолирует резервный путь Qt на любой платформе.
        QCoreApplication::setApplicationName(QFileInfo(tempData_.path()).fileName());
        previousDataDir_ = qgetenv("EXPENSE_TRACKER_DATA_DIR");
        QVERIFY(qputenv("EXPENSE_TRACKER_DATA_DIR", tempData_.path().toLocal8Bit()));
    }

    void cleanup()
    {
        if (previousDataDir_.isNull())
            qunsetenv("EXPENSE_TRACKER_DATA_DIR");
        else
            qputenv("EXPENSE_TRACKER_DATA_DIR", previousDataDir_);
        const auto path = cachePath();
        QVERIFY(!QFile::exists(path) || QFile::remove(path));
    }

    void cachedRatesUseTheConfiguredDataDirectory()
    {
        QVERIFY(writeFixture(cachePath(), cacheData(QDateTime::currentDateTimeUtc().addSecs(-120))));
        const auto state = openAndReadRates();
        QVERIFY(state.found);
        QCOMPARE(state.currencies, (QStringList{"USD", "EUR"}));
        const QLocale locale;
        QCOMPARE(state.converted, (QStringList{
            locale.toString(5.0, 'f', 2), locale.toString(4.0, 'f', 2)}));
    }

    void staleCacheRemainsUsable()
    {
        QVERIFY(writeFixture(cachePath(), cacheData(QDateTime::currentDateTimeUtc().addSecs(-7200))));
        const auto state = openAndReadRates();
        QVERIFY(state.found);
        QCOMPARE(state.currencies.size(), qsizetype(2));
        QVERIFY(state.info.contains(QStringLiteral("старше часа")));
    }

    void malformedOrMissingCacheShowsNoQuotes_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::newRow("missing") << QStringLiteral("missing");
        QTest::newRow("malformed-json") << QStringLiteral("malformed");
        QTest::newRow("future-fetch-date") << QStringLiteral("future");
        QTest::newRow("unsupported-version") << QStringLiteral("version");
        QTest::newRow("oversized-file") << QStringLiteral("oversized");
    }

    void malformedOrMissingCacheShowsNoQuotes()
    {
        QFETCH(QString, fixture);
        const auto now = QDateTime::currentDateTimeUtc();
        if (fixture == "malformed")
            QVERIFY(writeFixture(cachePath(), "{not JSON"));
        else if (fixture == "future")
            QVERIFY(writeFixture(cachePath(), cacheData(now.addSecs(7200))));
        else if (fixture == "version")
            QVERIFY(writeFixture(cachePath(), cacheData(now.addSecs(-120), 2)));
        else if (fixture == "oversized")
            QVERIFY(writeFixture(cachePath(), QByteArray(129 * 1024, ' ') + cacheData(now.addSecs(-120))));
        const auto state = openAndReadRates();
        QVERIFY(state.found);
        QVERIFY(state.currencies.isEmpty());
        QVERIFY(!state.info.isEmpty());
    }

private:
    QString cachePath() const
    {
        return tempData_.filePath("exchange-rates-v1.json");
    }

    QTemporaryDir tempData_;
    QByteArray previousDataDir_;
};

QTEST_MAIN(RateCacheTests)
#include "expense_rate_cache_tests.moc"
