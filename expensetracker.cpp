#include "expensetracker.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>

#include <limits>
#include <utility>

QString formatAmount(qint64 kopecks)
{
    return QStringLiteral("%1,%2 ₽").arg(kopecks / 100)
        .arg(kopecks % 100, 2, 10, QLatin1Char('0'));
}

ExpenseTracker::ExpenseTracker(QString historyPath, QObject *parent)
    : QAbstractListModel(parent), historyPath_(std::move(historyPath))
{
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
    historyLoaded_ = false;
    QFile file(historyPath_);
    if (!file.exists()) {
        historyLoaded_ = true;
        replaceHistory({}, 0);
        return;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        emit errorOccurred(tr("Не удалось открыть историю: %1").arg(file.errorString()));
        return;
    }

    const auto document = QJsonDocument::fromJson(file.readAll());
    if (!document.isArray()) {
        emit errorOccurred(tr("История расходов повреждена."));
        return;
    }

    QList<Expense> loaded;
    qint64 total = 0;
    for (const auto entry : document.array()) {
        const auto object = entry.toObject();
        const auto kopecks = object.value("kopecks").toInteger();
        const auto title = object.value("title").toString();
        if (kopecks <= 0 || title.trimmed().isEmpty()
            || kopecks > std::numeric_limits<qint64>::max() - total) {
            emit errorOccurred(tr("История содержит некорректный расход."));
            return;
        }
        const QString dateText = object.value("date").toString();
        const auto date = QDate::fromString(dateText, Qt::ISODate);
        if (!dateText.isEmpty() && !date.isValid()) {
            emit errorOccurred(tr("История содержит некорректную дату расхода."));
            return;
        }
        loaded.append({kopecks, title, object.value("category").toString(),
                       object.value("note").toString(), date});
        total += kopecks;
    }
    historyLoaded_ = true;
    replaceHistory(std::move(loaded), total);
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
    loadHistory();
    return historyLoaded_;
}

bool ExpenseTracker::makeExpense(Expense &result, const QString &amount,
                                 const QString &title, const QString &category,
                                 const QString &note, const QDate &date, qint64 otherTotal)
{
    // Храним деньги в целых копейках, чтобы итог не зависел от округления double.
    static const QRegularExpression amountPattern(
        QStringLiteral(R"(^([0-9]+)(?:[.,]([0-9]{1,2}))?$)"));
    const auto match = amountPattern.match(amount.trimmed());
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
    lock.unlock();
    emit expenseAdded(expense);
}

bool ExpenseTracker::saveHistory(const QList<Expense> &expenses)
{
    QJsonArray entries;
    for (const auto &expense : expenses) {
        QJsonObject entry{{"kopecks", expense.kopecks}, {"title", expense.title},
                          {"category", expense.category}, {"note", expense.note}};
        if (expense.date.isValid())
            entry.insert("date", expense.date.toString(Qt::ISODate));
        entries.append(entry);
    }

    QSaveFile file(historyPath_);
    if (file.open(QIODevice::WriteOnly)) {
        const auto data = QJsonDocument(entries).toJson();
        if (file.write(data) == data.size() && file.commit())
            return true;
    }
    emit errorOccurred(tr("Не удалось записать историю: %1").arg(file.errorString()));
    return false;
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
