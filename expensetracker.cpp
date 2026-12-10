#include "expensetracker.h"
#include "expensexml.h"
#include "expenseaudit.h"

#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QStandardPaths>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlTableModel>
#include <QUuid>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>

#include <limits>
#include <utility>

QString expenseDataDirectory()
{
    const auto overridePath = qEnvironmentVariable("EXPENSE_TRACKER_DATA_DIR");
    const auto directory = overridePath.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        : QDir(overridePath).absolutePath();
    QDir().mkpath(directory);
    return directory;
}

QString defaultHistoryPath()
{
    return QDir(expenseDataDirectory()).filePath("expenses.sqlite");
}

QString formatAmount(qint64 kopecks)
{
    return QStringLiteral("%1,%2 ₽").arg(kopecks / 100)
        .arg(kopecks % 100, 2, 10, QLatin1Char('0'));
}

ExpenseTracker::ExpenseTracker(QString historyPath, QObject *parent)
    : QAbstractListModel(parent), historyPath_(std::move(historyPath)),
      connectionName_(QUuid::createUuid().toString(QUuid::WithoutBraces))
{
}

ExpenseTracker::~ExpenseTracker()
{
    if (database_.isValid()) {
        database_.close();
        database_ = QSqlDatabase{};
        QSqlDatabase::removeDatabase(connectionName_);
    }
}

bool ExpenseTracker::openDatabase()
{
    if (database_.isOpen())
        return true;
    if (!database_.isValid()) {
        database_ = QSqlDatabase::addDatabase("QSQLITE", connectionName_);
        database_.setDatabaseName(historyPath_);
    }
    if (!database_.open()) {
        emit errorOccurred(database_.lastError().text());
        return false;
    }
    QSqlQuery query(database_);
    if (!query.exec("CREATE TABLE IF NOT EXISTS expenses ("
                    "id INTEGER PRIMARY KEY, kopecks INTEGER NOT NULL CHECK(kopecks > 0), "
                    "title TEXT NOT NULL, category TEXT NOT NULL, note TEXT NOT NULL, "
                    "expense_date TEXT NOT NULL)")) {
        emit errorOccurred(query.lastError().text());
        database_.close();
        return false;
    }
    return true;
}

bool ExpenseTracker::migrateDatabase()
{
    QSqlQuery version(database_);
    if (!version.exec("PRAGMA user_version") || !version.next()) {
        emit errorOccurred(version.lastError().text());
        return false;
    }
    const int schemaVersion = version.value(0).toInt();
    version.finish();
    if (schemaVersion == 1)
        return true;
    if (schemaVersion != 0) {
        emit errorOccurred(tr("Неподдерживаемая версия базы расходов."));
        return false;
    }

    auto prior = QDir(QFileInfo(historyPath_).absolutePath()).filePath("history.json");
    if (!QFile::exists(prior))
        prior = QFileInfo("history.txt").absoluteFilePath();
    QList<Expense> entries;
    qint64 total = 0;
    if (QFile::exists(prior) && !readJson(prior, entries, total))
        return false;
    return saveHistory(entries);
}

const QList<Expense> &ExpenseTracker::expenses() const
{
    return expenses_;
}

qint64 ExpenseTracker::total() const
{
    return total_;
}

void ExpenseTracker::loadHistory()
{
    ExpenseAudit audit("load");
    QLockFile lock(historyPath_ + ".lock");
    audit.result(prepareHistory(lock));
}

bool ExpenseTracker::readDatabase()
{
    if (!openDatabase() || !migrateDatabase())
        return false;
    QSqlTableModel table(nullptr, database_);
    table.setTable("expenses");
    table.setSort(0, Qt::AscendingOrder);
    if (!table.select()) {
        emit errorOccurred(table.lastError().text());
        return false;
    }
    while (table.canFetchMore())
        table.fetchMore();
    QList<Expense> loaded;
    qint64 total = 0;
    for (int row = 0; row < table.rowCount(); ++row) {
        const auto money = table.index(row, 1).data().toLongLong();
        const auto title = table.index(row, 2).data().toString();
        const auto category = table.index(row, 3).data().toString();
        const auto note = table.index(row, 4).data().toString();
        const auto textDate = table.index(row, 5).data().toString();
        const auto date = QDate::fromString(textDate, Qt::ISODate);
        if (money <= 0 || money > std::numeric_limits<qint64>::max() - total
            || title.trimmed().isEmpty() || (!textDate.isEmpty() && !date.isValid())) {
            emit errorOccurred(tr("База содержит некорректный расход."));
            return false;
        }
        total += money;
        loaded.append({money, title, category, note, date});
    }
    replaceHistory(std::move(loaded), total);
    return true;
}

bool ExpenseTracker::readJson(const QString &path, QList<Expense> &loaded, qint64 &total)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        emit errorOccurred(tr("Не удалось открыть историю: %1").arg(file.errorString()));
        return false;
    }

    const auto document = QJsonDocument::fromJson(file.readAll());
    if (!document.isArray()) {
        emit errorOccurred(tr("История расходов повреждена."));
        return false;
    }

    for (const auto entry : document.array()) {
        const auto object = entry.toObject();
        const auto kopecks = object.value("kopecks").toInteger();
        const auto title = object.value("title").toString();
        if (kopecks <= 0 || title.trimmed().isEmpty()
            || kopecks > std::numeric_limits<qint64>::max() - total) {
            emit errorOccurred(tr("История содержит некорректный расход."));
            return false;
        }
        const QString dateText = object.value("date").toString();
        const auto date = QDate::fromString(dateText, Qt::ISODate);
        if (!dateText.isEmpty() && !date.isValid()) {
            emit errorOccurred(tr("История содержит некорректную дату расхода."));
            return false;
        }
        loaded.append({kopecks, title, object.value("category").toString(),
                       object.value("note").toString(), date});
        total += kopecks;
    }
    return true;
}

void ExpenseTracker::replaceHistory(QList<Expense> expenses, qint64 total)
{
    if (expenses_ == expenses)
        return;

    beginResetModel();
    expenses_ = std::move(expenses);
    total_ = total;
    endResetModel();
}

bool ExpenseTracker::prepareHistory(QLockFile &lock)
{
    if (!lock.tryLock()) {
        emit errorOccurred(tr("История занята или недоступна для записи."));
        return false;
    }
    // Повторно читаем историю под блокировкой на случай другой копии приложения.
    return readDatabase();
}

const QRegularExpression &expenseAmountPattern()
{
    // Храним деньги в целых копейках, чтобы итог не зависел от округления double.
    static const QRegularExpression amountPattern(
        QStringLiteral(R"(^([0-9]+)(?:[.,]([0-9]{1,2}))?$)"));
    return amountPattern;
}

bool ExpenseTracker::makeExpense(Expense &result, const QString &amount,
                                 const QString &title, const QString &category,
                                 const QString &note, const QDate &date, qint64 otherTotal)
{
    Q_ASSERT(otherTotal >= 0);
    const auto match = expenseAmountPattern().match(amount.trimmed());
    bool valid = false;
    const qint64 rubles = match.captured(1).toLongLong(&valid);
    const qint64 cents = match.captured(2).leftJustified(2, QLatin1Char('0')).toInt();
    const auto remaining = std::numeric_limits<qint64>::max() - otherTotal;
    if (!valid || (rubles == 0 && cents == 0) || cents > remaining
        || rubles > (remaining - cents) / 100) {
        emit errorOccurred(tr("Введите допустимую положительную сумму с точностью до копеек."));
        return false;
    }
    if (title.trimmed().isEmpty()) {
        emit errorOccurred(tr("Введите название расхода."));
        return false;
    }
    if (title.trimmed().size() > MAX_EXPENSE_TITLE
        || category.trimmed().size() > MAX_EXPENSE_CATEGORY
        || note.trimmed().size() > MAX_EXPENSE_NOTE) {
        emit errorOccurred(tr("Слишком длинное название, категория или комментарий."));
        return false;
    }

    if (!date.isValid()) {
        emit errorOccurred(tr("Укажите дату расхода."));
        return false;
    }

    result = {rubles * 100 + cents, title.trimmed(), category.trimmed(),
              note.trimmed(), date};
    return true;
}

void ExpenseTracker::addExpense(const QString &amount, const QString &title,
                                const QString &category, const QString &note,
                                const QDate &date)
{
    ExpenseAudit audit("add");
    QLockFile lock(historyPath_ + QStringLiteral(".lock"));
    if (!prepareHistory(lock))
        return;

    Expense expense;
    if (!makeExpense(expense, amount, title, category, note, date, total_))
        return;
    auto updated = expenses_;
    updated.append(expense);
    if (!saveHistory(updated))
        return;

    const int row = rowCount();
    beginInsertRows({}, row, row);
    expenses_ = std::move(updated);
    total_ += expense.kopecks;
    endInsertRows();
    Q_ASSERT(total_ >= expense.kopecks);
    lock.unlock();
    audit.success();
    emit expenseAdded(expense);
}

QByteArray ExpenseTracker::serialize(const QList<Expense> &expenses) const
{
    QJsonArray entries;
    for (const auto &expense : expenses) {
        QJsonObject entry{{"kopecks", expense.kopecks}, {"title", expense.title},
                          {"category", expense.category}, {"note", expense.note}};
        if (expense.date.isValid())
            entry.insert("date", expense.date.toString(Qt::ISODate));
        entries.append(entry);
    }

    return QJsonDocument(entries).toJson();
}

bool ExpenseTracker::writeJson(const QString &path, const QList<Expense> &expenses)
{
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        const auto data = serialize(expenses);
        if (file.write(data) == data.size() && file.commit())
            return true;
    }
    emit errorOccurred(tr("Не удалось записать историю: %1").arg(file.errorString()));
    return false;
}

bool ExpenseTracker::saveHistory(const QList<Expense> &expenses)
{
    if (!database_.transaction()) {
        emit errorOccurred(database_.lastError().text());
        return false;
    }
    QSqlQuery query(database_);
    const auto fail = [this, &query](const QString &message) {
        query.finish();
        database_.rollback();
        emit errorOccurred(message);
        return false;
    };
    if (!query.exec("DELETE FROM expenses")
        || !query.prepare("INSERT INTO expenses(kopecks, title, category, note, expense_date) "
                          "VALUES (?, ?, ?, ?, ?)"))
        return fail(query.lastError().text());
    for (const auto &expense : expenses) {
        query.bindValue(0, expense.kopecks);
        query.bindValue(1, expense.title);
        query.bindValue(2, expense.category.isNull() ? QStringLiteral("") : expense.category);
        query.bindValue(3, expense.note.isNull() ? QStringLiteral("") : expense.note);
        query.bindValue(4, expense.date.isValid() ? expense.date.toString(Qt::ISODate)
                                                 : QStringLiteral(""));
        if (!query.exec())
            return fail(query.lastError().text());
    }
    if (!query.exec("PRAGMA user_version = 1"))
        return fail(query.lastError().text());
    query.finish();
    if (!database_.commit())
        return fail(database_.lastError().text());
    return true;
}

bool ExpenseTracker::exportJson(const QString &path)
{
    ExpenseAudit audit("export_json");
    if (QFileInfo(path).absoluteFilePath() == QFileInfo(historyPath_).absoluteFilePath()) {
        emit errorOccurred(tr("Выберите отдельный файл для экспорта."));
        return false;
    }
    QLockFile lock(historyPath_ + ".lock");
    return audit.result(prepareHistory(lock) && writeJson(path, expenses_));
}

bool ExpenseTracker::importJson(const QString &path)
{
    ExpenseAudit audit("import_json");
    QList<Expense> loaded;
    qint64 total = 0;
    if (!readJson(path, loaded, total))
        return false;
    QLockFile lock(historyPath_ + ".lock");
    if (!prepareHistory(lock) || !saveHistory(loaded))
        return false;
    replaceHistory(std::move(loaded), total);
    audit.success();
    return true;
}

bool ExpenseTracker::exportXml(const QString &path)
{
    ExpenseAudit audit("export_xml");
    const QFileInfo target(path), database(historyPath_);
    const auto canonicalTarget = target.canonicalFilePath();
    const auto canonicalDatabase = database.canonicalFilePath();
    if (path.isEmpty() || target.absoluteFilePath() == database.absoluteFilePath()
        || (!canonicalTarget.isEmpty() && canonicalTarget == canonicalDatabase)) {
        emit errorOccurred(tr("Выберите отдельный XML-файл, не базу расходов."));
        return false;
    }

    QLockFile lock(historyPath_ + ".lock");
    if (!prepareHistory(lock))
        return false;
    QString error;
    if (!writeExpenseXml(path, expenses_, error)) {
        emit errorOccurred(error);
        return false;
    }
    audit.success();
    return true;
}

bool ExpenseTracker::replaceFromXml(QList<Expense> entries, qint64 total,
                                    const QList<Expense> &confirmedHistory)
{
    ExpenseAudit audit("import_xml");
    QLockFile lock(historyPath_ + ".lock");
    if (!prepareHistory(lock))
        return false;
    // Проверяем ту же историю, которую пользователь разрешил заменить.
    if (expenses_ != confirmedHistory) {
        emit errorOccurred(tr("История изменилась в другой копии. Запустите импорт заново."));
        return false;
    }

    if (!saveHistory(entries))
        return false;
    replaceHistory(std::move(entries), total);
    audit.success();
    return true;
}

void ExpenseTracker::showExpenses()
{
    emit expensesReady(expenses_);
}

void ExpenseTracker::showTotal()
{
    emit totalReady(total_);
}

void ExpenseTracker::rejectInput(const QString &message)
{
    emit errorOccurred(message);
}
