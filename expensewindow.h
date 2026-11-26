#pragma once

#include <QMainWindow>

class ExpenseTracker;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QListView;
class QPlainTextEdit;

class ExpenseWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit ExpenseWindow(QWidget *parent = nullptr);

private:
    QWidget *createExpenseForm(QWidget *parent);
    QWidget *createHistoryPanel(QWidget *parent);
    void setupActions();
    void removeSelectedExpense();
    void clearHistory();
    void submitExpense();
    void resetForm();
    void updateSummary();

    ExpenseTracker *tracker_;
    QDateEdit *date_;
    QLineEdit *title_;
    QLineEdit *amount_;
    QComboBox *category_;
    QPlainTextEdit *note_;
    QListView *list_;
    QLabel *summary_;
};
