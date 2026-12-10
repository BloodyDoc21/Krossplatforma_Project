#pragma once

#include <QMainWindow>

class ExpenseTracker;
class QBoxLayout;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QListView;
class QModelIndex;
class QPlainTextEdit;
class QResizeEvent;
class QSortFilterProxyModel;

class ExpenseWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit ExpenseWindow(QWidget *parent = nullptr);

protected:
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    QWidget *createExpenseForm(QWidget *parent);
    QWidget *createHistoryPanel(QWidget *parent);
    void setupActions();
    void showExpenseDialog(bool editing);
    void removeSelectedExpense();
    void clearHistory();
    void submitExpense();
    void resetForm();
    void startXmlImport(const QString &path);
    void updateSummary();
    void updateHistoryCategories();
    QModelIndex selectedExpense() const;

    ExpenseTracker *tracker_;
    QBoxLayout *panels_ = nullptr;
    QDateEdit *date_;
    QLineEdit *title_;
    QLineEdit *amount_;
    QComboBox *category_;
    QPlainTextEdit *note_;
    QListView *list_;
    QLabel *summary_;
    QLineEdit *historySearch_ = nullptr;
    QComboBox *historyCategory_ = nullptr;
    QSortFilterProxyModel *historyFilter_ = nullptr;
};
