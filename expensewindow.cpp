#include "expensewindow.h"
#include "expensetracker.h"

#include <QComboBox>
#include <QDateEdit>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStatusBar>
#include <QVBoxLayout>

ExpenseWindow::ExpenseWindow(QWidget *parent)
    : QMainWindow(parent),
      tracker_(new ExpenseTracker(QStringLiteral("history.txt"), this))
{
    setWindowTitle(tr("Трекер расходов"));

    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->addWidget(createExpenseForm(central));
    layout->addWidget(createHistoryPanel(central), 1);
    setCentralWidget(central);

    connect(tracker_, &ExpenseTracker::rowsInserted, this, &ExpenseWindow::updateSummary);
    connect(tracker_, &ExpenseTracker::rowsRemoved, this, &ExpenseWindow::updateSummary);
    connect(tracker_, &ExpenseTracker::modelReset, this, &ExpenseWindow::updateSummary);
    connect(tracker_, &ExpenseTracker::errorOccurred, this, [this](const QString &error) {
        statusBar()->showMessage(error);
    });
    connect(tracker_, &ExpenseTracker::expenseAdded, this, [this] {
        resetForm();
        list_->scrollToBottom();
        statusBar()->showMessage(tr("Расход сохранён."), 4000);
    });

    resize(720, 640);
    statusBar()->showMessage(tr("Готово"));
    tracker_->loadHistory();
    updateSummary();
    title_->setFocus();
}

QWidget *ExpenseWindow::createExpenseForm(QWidget *parent)
{
    auto *group = new QGroupBox(tr("Новый расход"), parent);
    auto *column = new QVBoxLayout(group);
    auto *form = new QFormLayout;
    column->addLayout(form);

    date_ = new QDateEdit(QDate::currentDate(), group);
    date_->setObjectName(QStringLiteral("expenseDate"));
    date_->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    date_->setCalendarPopup(true);
    form->addRow(tr("Дата"), date_);

    title_ = new QLineEdit(group);
    title_->setObjectName(QStringLiteral("expenseTitle"));
    title_->setPlaceholderText(tr("Например, обед"));
    form->addRow(tr("Название"), title_);

    amount_ = new QLineEdit(group);
    amount_->setObjectName(QStringLiteral("expenseAmount"));
    amount_->setPlaceholderText(tr("Например, 350,50"));
    form->addRow(tr("Сумма, ₽"), amount_);

    category_ = new QComboBox(group);
    category_->setObjectName(QStringLiteral("expenseCategory"));
    category_->addItem(tr("Без категории"), QString());
    for (const auto &category : {tr("Еда"), tr("Транспорт"), tr("Покупки"), tr("Другое")})
        category_->addItem(category, category);
    form->addRow(tr("Категория"), category_);

    note_ = new QPlainTextEdit(group);
    note_->setObjectName(QStringLiteral("expenseNote"));
    note_->setPlaceholderText(tr("Необязательно"));
    note_->setMinimumHeight(64);
    note_->setMaximumHeight(110);
    form->addRow(tr("Комментарий"), note_);

    auto *actions = new QHBoxLayout;
    actions->addStretch();
    auto *reset = new QPushButton(tr("Сбросить"), group);
    reset->setObjectName(QStringLiteral("resetExpense"));
    auto *save = new QPushButton(tr("Сохранить расход"), group);
    save->setObjectName(QStringLiteral("saveExpense"));
    actions->addWidget(reset);
    actions->addWidget(save);
    column->addLayout(actions);

    connect(reset, &QPushButton::clicked, this, &ExpenseWindow::resetForm);
    connect(save, &QPushButton::clicked, this, &ExpenseWindow::submitExpense);
    connect(amount_, &QLineEdit::returnPressed, this, &ExpenseWindow::submitExpense);
    return group;
}

QWidget *ExpenseWindow::createHistoryPanel(QWidget *parent)
{
    auto *group = new QGroupBox(tr("История расходов"), parent);
    auto *layout = new QVBoxLayout(group);
    list_ = new QListView(group);
    list_->setObjectName(QStringLiteral("expenses"));
    list_->setModel(tracker_);
    list_->setEditTriggers(QAbstractItemView::DoubleClicked);
    layout->addWidget(list_, 1);

    summary_ = new QLabel(group);
    summary_->setObjectName(QStringLiteral("historySummary"));
    layout->addWidget(summary_);
    return group;
}

void ExpenseWindow::submitExpense()
{
    tracker_->addExpense(amount_->text(), title_->text(), category_->currentData().toString(),
                         note_->toPlainText(), date_->date());
}

void ExpenseWindow::resetForm()
{
    date_->setDate(QDate::currentDate());
    title_->clear();
    amount_->clear();
    category_->setCurrentIndex(0);
    note_->clear();
    title_->setFocus();
}

void ExpenseWindow::updateSummary()
{
    summary_->setText(tr("Записей: %1  ·  Итого: %2")
                          .arg(tracker_->rowCount()).arg(formatAmount(tracker_->total())));
}
