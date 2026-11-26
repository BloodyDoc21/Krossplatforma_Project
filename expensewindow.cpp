#include "expensewindow.h"
#include "expensetracker.h"

#include <QAction>
#include <QComboBox>
#include <QDateEdit>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenuBar>
#include <QMessageBox>
#include <QPersistentModelIndex>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QResizeEvent>
#include <QStatusBar>
#include <QStyle>
#include <QToolBar>
#include <QVBoxLayout>

ExpenseWindow::ExpenseWindow(QWidget *parent)
    : QMainWindow(parent),
      tracker_(new ExpenseTracker(QStringLiteral("history.txt"), this))
{
    setWindowTitle(tr("Трекер расходов"));

    auto *central = new QWidget(this);
    panels_ = new QVBoxLayout(central);
    panels_->setObjectName(QStringLiteral("expensePanels"));
    panels_->setContentsMargins(12, 12, 12, 12);
    panels_->setSpacing(12);
    panels_->addWidget(createExpenseForm(central));
    panels_->addWidget(createHistoryPanel(central), 1);
    setCentralWidget(central);
    setupActions();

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

void ExpenseWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    if (!panels_)
        return;

    constexpr int sideBySideWidth = 850;
    const bool wide = event->size().width() >= sideBySideWidth;
    const auto direction = wide ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom;
    if (panels_->direction() != direction) {
        panels_->setDirection(direction);
        panels_->setStretch(0, wide ? 1 : 0);
    }
}

QWidget *ExpenseWindow::createExpenseForm(QWidget *parent)
{
    auto *group = new QGroupBox(tr("Новый расход"), parent);
    auto *column = new QVBoxLayout(group);
    auto *form = new QFormLayout;
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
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
    column->addStretch();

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

void ExpenseWindow::setupActions()
{
    auto *file = menuBar()->addMenu(tr("Файл"));
    auto *expenses = menuBar()->addMenu(tr("Расходы"));
    auto *help = menuBar()->addMenu(tr("Справка"));

    auto *newExpense = file->addAction(style()->standardIcon(QStyle::SP_FileIcon),
                                      tr("Новый расход"));
    newExpense->setObjectName(QStringLiteral("newExpenseAction"));
    newExpense->setShortcut(QKeySequence::New);
    connect(newExpense, &QAction::triggered, this, &ExpenseWindow::resetForm);

    auto *save = file->addAction(style()->standardIcon(QStyle::SP_DialogSaveButton),
                                 tr("Сохранить расход"));
    save->setObjectName(QStringLiteral("saveExpenseAction"));
    save->setShortcut(QKeySequence::Save);
    connect(save, &QAction::triggered, this, &ExpenseWindow::submitExpense);
    file->addSeparator();
    auto *quit = file->addAction(tr("Выход"));
    quit->setShortcut(QKeySequence::Quit);
    connect(quit, &QAction::triggered, this, &QWidget::close);

    auto *remove = expenses->addAction(style()->standardIcon(QStyle::SP_TrashIcon),
                                       tr("Удалить выбранный расход…"));
    remove->setObjectName(QStringLiteral("removeExpenseAction"));
    connect(remove, &QAction::triggered, this, &ExpenseWindow::removeSelectedExpense);
    const auto updateRemove = [this, remove] {
        remove->setEnabled(list_->selectionModel()->hasSelection());
    };
    connect(list_->selectionModel(), &QItemSelectionModel::selectionChanged, this, updateRemove);
    connect(tracker_, &ExpenseTracker::modelReset, this, updateRemove);
    updateRemove();

    auto *clear = expenses->addAction(tr("Очистить историю…"));
    clear->setObjectName(QStringLiteral("clearHistoryAction"));
    connect(clear, &QAction::triggered, this, &ExpenseWindow::clearHistory);
    const auto updateClear = [this, clear] { clear->setEnabled(tracker_->rowCount() > 0); };
    connect(tracker_, &ExpenseTracker::rowsInserted, this, updateClear);
    connect(tracker_, &ExpenseTracker::rowsRemoved, this, updateClear);
    connect(tracker_, &ExpenseTracker::modelReset, this, updateClear);
    updateClear();

    auto *about = help->addAction(tr("О программе"));
    connect(about, &QAction::triggered, this, [this] {
        QMessageBox::about(this, tr("Трекер расходов"),
                           tr("Записывайте расходы по датам и категориям "
                              "и просматривайте сохранённую историю."));
    });

    auto *toolbar = new QToolBar(tr("Расходы"), this);
    toolbar->setObjectName(QStringLiteral("expenseToolbar"));
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolbar->addAction(newExpense);
    toolbar->addAction(save);
    toolbar->addAction(remove);
    addToolBar(Qt::TopToolBarArea, toolbar);
}

void ExpenseWindow::removeSelectedExpense()
{
    const auto selection = list_->selectionModel()->selectedIndexes();
    if (selection.isEmpty())
        return;

    const QPersistentModelIndex selected(selection.first());
    const auto answer = QMessageBox::question(this, tr("Удаление расхода"),
                                              tr("Удалить выбранный расход?"),
                                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer == QMessageBox::Yes && selected.isValid() && tracker_->removeRow(selected.row()))
        statusBar()->showMessage(tr("Расход удалён."), 4000);
}

void ExpenseWindow::clearHistory()
{
    const auto answer = QMessageBox::question(this, tr("Очистка истории"),
                                              tr("Удалить все расходы из истории?"),
                                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer == QMessageBox::Yes && tracker_->clearExpenses())
        statusBar()->showMessage(tr("История очищена."), 4000);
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
