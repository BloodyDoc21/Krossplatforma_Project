/************************************************************************
 * Главное окно: форма расхода, история и команды приложения.
 ***********************************************************************/
#pragma once

#include <QMainWindow>

class ExpenseTracker;
class QBoxLayout;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QTableView;
class QModelIndex;
class QPlainTextEdit;
class QResizeEvent;
class ExpenseHistoryProxy;

// Связывает форму расхода с историей: ввод, выбор записи, редактирование и просмотр итогов.
class ExpenseWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit ExpenseWindow(QWidget *parent = nullptr);

protected:
    // Геометрия окна сохраняется отдельно от расходов, которые записываются при каждом изменении.
    void closeEvent(QCloseEvent *event) override;
    // На узком экране размещает историю под формой, не пересоздавая виджеты.
    void resizeEvent(QResizeEvent *event) override;

private:
    QWidget *createExpenseForm(QWidget *parent);
    QWidget *createHistoryPanel(QWidget *parent);
    // Связывает команды меню, панели и клавиатуры с общими обработчиками.
    void setupActions();
    // При редактировании удерживает индекс выбранной записи до сохранения, а не только номер строки.
    void showExpenseDialog(bool editing);
    // После подтверждения снова проверяет выбранный индекс: пока открыт диалог, запись могла исчезнуть.
    void removeSelectedExpense();
    void clearHistory();
    void submitExpense();
    void resetForm();
    void startXmlImport(const QString &path);
    // При фильтрации суммирует только видимые строки, общий итог модели не меняет.
    void updateSummary();
    // После обновления истории сохраняет прежний фильтр, если его категория ещё есть.
    void updateHistoryCategories();
    // Переводит позицию выделения из отфильтрованного списка в индекс исходной модели.
    QModelIndex selectedExpense() const;

    ExpenseTracker *tracker_;
    QBoxLayout *panels_ = nullptr;
    QDateEdit *date_;
    QLineEdit *title_;
    QLineEdit *amount_;
    QComboBox *category_;
    QPlainTextEdit *note_;
    QTableView *list_;
    QLabel *summary_;
    QLineEdit *historySearch_ = nullptr;
    QComboBox *historyCategory_ = nullptr;
    ExpenseHistoryProxy *historyFilter_ = nullptr;
};
