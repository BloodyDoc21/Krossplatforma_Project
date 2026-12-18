/************************************************************************
 * Модель расходов, проверка данных и хранение истории в SQLite.
 ***********************************************************************/
#pragma once

#include <QAbstractListModel>
#include <QDate>
#include <QSqlDatabase>
#include <QList>
#include <QString>
#include <QStringView>

class QLockFile;
class QRegularExpression;

// Запись расхода. Сумма хранится в целых копейках, дата не содержит времени.
struct Expense
{
    qint64 kopecks;
    QString title;
    QString category;
    QString note;
    QDate date;

    bool operator==(const Expense &other) const
    {
        return kopecks == other.kopecks && title == other.title
            && category == other.category && note == other.note && date == other.date;
    }
};

QString formatAmount(qint64 kopecks);
QString expenseDataDirectory();
QString defaultHistoryPath();
const QRegularExpression &expenseAmountPattern();
inline constexpr qsizetype MAX_EXPENSE_TITLE = 512;
inline constexpr qsizetype MAX_EXPENSE_CATEGORY = 256;
inline constexpr qsizetype MAX_EXPENSE_NOTE = 4096;

// Длина измеряется в тех же единицах UTF-16, что и в полях формы.
// Принимаем только символы XML 1.0, чтобы запись сохранялась в обоих форматах.
inline bool validExpenseText(QStringView text, qsizetype maxLength)
{
    if (text.size() > maxLength)
        return false;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const auto c = text.at(i).unicode();
        if (QChar::isHighSurrogate(c)) {
            if (++i == text.size() || !text.at(i).isLowSurrogate())
                return false;
        } else if (QChar::isLowSurrogate(c)
                   || (c < 0x20 && c != 0x09 && c != 0x0a && c != 0x0d)
                   || c == 0xfffe || c == 0xffff) {
            return false;
        }
    }
    return true;
}

// Модель истории расходов: проверяет изменения и сохраняет их в SQLite до обновления списка.
class ExpenseTracker : public QAbstractListModel
{
    Q_OBJECT

public:
    explicit ExpenseTracker(QString historyPath, QObject *parent = nullptr);
    ~ExpenseTracker() override;
    const QList<Expense> &expenses() const;
    qint64 total() const;

    int rowCount(const QModelIndex &parent = {}) const override;
    // Для списка форматирует расход, редактору отдаёт название, для подсказки экранирует текст заметки.
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    // Встроенное редактирование списка меняет только название, остальные поля сохраняются.
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;
    bool removeRows(int row, int count, const QModelIndex &parent = {}) override;
    // Очистка сбрасывает модель целиком, в отличие от удаления отдельных строк.
    bool clearExpenses();
    // Пишет актуальную историю в отдельный файл; саму базу выбирать нельзя.
    bool exportJson(const QString &path);
    bool importJson(const QString &path);
    // Заменяет историю, только если она совпадает с той, которую видел пользователь при подтверждении.
    bool importJson(const QString &path, QList<Expense> confirmedHistory);
    bool exportXml(const QString &path);
    // Пересчитывает итог по импортируемым строкам перед их записью в SQLite.
    bool replaceFromXml(QList<Expense> entries, qint64 total, QList<Expense> confirmedHistory);
    bool updateExpense(const QModelIndex &index, const QString &amount,
                       const QString &title, const QString &category,
                       const QString &note, const QDate &date);

public slots:
    void loadHistory();
    // Сигнал о новом расходе приходит только после записи и обновления модели.
    void addExpense(const QString &amount, const QString &title,
                    const QString &category = {}, const QString &note = {},
                    const QDate &date = QDate::currentDate());
    void showExpenses();
    void showTotal();
    void rejectInput(const QString &message);

signals:
    void expenseAdded(const Expense &expense);
    void expensesReady(const QList<Expense> &expenses);
    void totalReady(qint64 kopecks);
    void errorOccurred(const QString &message);

private:
    // Разбирает сумму без double и проверяет, поместится ли она вместе с остальными расходами в qint64.
    bool makeExpense(Expense &result, const QString &amount, const QString &title,
                     const QString &category, const QString &note,
                     const QDate &date, qint64 otherTotal);
    // Оставляет блокировку у вызывающего кода: другие экземпляры не вмешаются между чтением и записью.
    bool prepareHistory(QLockFile &lock);
    // После перечитывания базы отклоняет старый индекс, если модель пришлось сбросить.
    bool checkUnchanged(const QPersistentModelIndex &guard);
    // Подтверждение замены относится к конкретному списку: чужие изменения требуют нового подтверждения.
    bool checkImportHistory(const QList<Expense> &confirmedHistory);
    // Не сбрасывает модель при совпадении записей, чтобы не потерять выделение и индексы.
    void replaceHistory(QList<Expense> expenses, qint64 total);
    // Открывает собственное соединение модели и при первом запуске создаёт таблицу.
    bool openDatabase();
    // Читает все страницы выборки и проверяет итог до замены уже показанной истории.
    bool readDatabase();
    // Переносит прежний JSON только для базы с нулевой версией; неизвестную версию не меняет.
    bool migrateDatabase();
    // Собирает импорт во временном списке; для старых записей допускает отсутствие даты.
    bool readJson(const QString &path, QList<Expense> &entries, qint64 &total);
    // Хранит сумму целым числом копеек и пропускает дату, если в старой записи её не было.
    QByteArray serialize(const QList<Expense> &expenses) const;
    // Заменяет файл через QSaveFile только после записи всего документа.
    bool writeJson(const QString &path, const QList<Expense> &expenses);
    // Заменяет строки и устанавливает версию схемы в одной транзакции; при ошибке откатывает обе операции.
    bool saveHistory(const QList<Expense> &expenses);
    // Сначала сохраняет укороченную историю, затем извещает представления об удалённых строках.
    bool removeRange(int row, int count, bool reset);

    QString historyPath_;
    QString connectionName_;
    QSqlDatabase database_;
    QList<Expense> expenses_;
    qint64 total_ = 0;
};
