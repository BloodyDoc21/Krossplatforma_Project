#pragma once

#include <QAbstractListModel>
#include <QDate>
#include <QSqlDatabase>
#include <QList>
#include <QString>

class QLockFile;
class QRegularExpression;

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

class ExpenseTracker : public QAbstractListModel
{
    Q_OBJECT

public:
    explicit ExpenseTracker(QString historyPath, QObject *parent = nullptr);
    ~ExpenseTracker() override;
    const QList<Expense> &expenses() const;
    qint64 total() const;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;
    bool removeRows(int row, int count, const QModelIndex &parent = {}) override;
    bool clearExpenses();
    bool exportJson(const QString &path);
    bool importJson(const QString &path);
    bool importJson(const QString &path, QList<Expense> confirmedHistory);
    bool exportXml(const QString &path);
    bool replaceFromXml(QList<Expense> entries, qint64 total, QList<Expense> confirmedHistory);
    bool updateExpense(const QModelIndex &index, const QString &amount,
                       const QString &title, const QString &category,
                       const QString &note, const QDate &date);

public slots:
    void loadHistory();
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
    bool makeExpense(Expense &result, const QString &amount, const QString &title,
                     const QString &category, const QString &note,
                     const QDate &date, qint64 otherTotal);
    bool prepareHistory(QLockFile &lock);
    bool checkUnchanged(const QPersistentModelIndex &guard);
    bool checkImportHistory(const QList<Expense> &confirmedHistory);
    void replaceHistory(QList<Expense> expenses, qint64 total);
    bool openDatabase();
    bool readDatabase();
    bool migrateDatabase();
    bool readJson(const QString &path, QList<Expense> &entries, qint64 &total);
    QByteArray serialize(const QList<Expense> &expenses) const;
    bool writeJson(const QString &path, const QList<Expense> &expenses);
    bool saveHistory(const QList<Expense> &expenses);
    bool removeRange(int row, int count, bool reset);

    QString historyPath_;
    QString connectionName_;
    QSqlDatabase database_;
    QList<Expense> expenses_;
    qint64 total_ = 0;
};
