#include "expensechart.h"
#include "expensewindow.h"
#include "expensetracker.h"

#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#include <QSequentialAnimationGroup>
#include <QIcon>
#include <QPalette>
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QDir>
#include <QSettings>
#include <QDialogButtonBox>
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
#include <QToolBar>
#include <QVBoxLayout>

ExpenseWindow::ExpenseWindow(QWidget *parent)
    : QMainWindow(parent),
      tracker_(new ExpenseTracker(defaultHistoryPath(), this))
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
    auto *chart = new QDockWidget(tr("Расходы по категориям"), this);
    chart->setFeatures(QDockWidget::NoDockWidgetFeatures);
    chart->setWidget(new ExpenseChart(tracker_, chart));
    addDockWidget(Qt::BottomDockWidgetArea, chart);
    setupActions();

    auto *notice = new QLabel(this);
    notice->setAccessibleName(tr("Уведомления"));
    statusBar()->addPermanentWidget(notice);
    auto *opacity = new QGraphicsOpacityEffect(notice);
    notice->setGraphicsEffect(opacity);
    auto *sequence = new QSequentialAnimationGroup(notice);
    auto *appear = new QPropertyAnimation(opacity, "opacity");
    appear->setDuration(180);
    appear->setStartValue(0.0);
    appear->setEndValue(1.0);
    appear->setEasingCurve(QEasingCurve::OutCubic);
    sequence->addAnimation(appear);
    sequence->addPause(1300);
    auto *hide = new QPropertyAnimation(opacity, "opacity");
    hide->setDuration(250);
    hide->setStartValue(1.0);
    hide->setEndValue(0.0);
    sequence->addAnimation(hide);
    notice->hide();
    connect(sequence, &QAbstractAnimation::finished, notice, &QWidget::hide);
    const auto notify = [notice, sequence](const QString &text) {
        sequence->stop();
        notice->setText(text);
        notice->show();
        sequence->start();
    };
    connect(tracker_, &ExpenseTracker::expenseAdded, this, [this, notify] {
        notify(tr("Добавлено"));
    });
    connect(tracker_, &ExpenseTracker::rowsRemoved, this, [this, notify] {
        notify(tr("Удалено"));
    });

    connect(tracker_, &ExpenseTracker::rowsInserted, this, &ExpenseWindow::updateSummary);
    connect(tracker_, &ExpenseTracker::rowsRemoved, this, &ExpenseWindow::updateSummary);
    connect(tracker_, &ExpenseTracker::modelReset, this, &ExpenseWindow::updateSummary);
    connect(tracker_, &ExpenseTracker::dataChanged, this, &ExpenseWindow::updateSummary);
    connect(tracker_, &ExpenseTracker::errorOccurred, this, [this](const QString &error) {
        statusBar()->showMessage(error);
    });
    connect(tracker_, &ExpenseTracker::expenseAdded, this, [this] {
        resetForm();
        list_->scrollToBottom();
        statusBar()->showMessage(tr("Расход сохранён."), 4000);
    });

    resize(720, 640);
    QSettings settings(QDir(expenseDataDirectory()).filePath("settings.ini"), QSettings::IniFormat);
    restoreGeometry(settings.value("window/geometry").toByteArray());
    statusBar()->showMessage(tr("Готово"));
    tracker_->loadHistory();
    updateSummary();
    title_->setFocus();
}

void ExpenseWindow::closeEvent(QCloseEvent *event)
{
    QSettings settings(QDir(expenseDataDirectory()).filePath("settings.ini"), QSettings::IniFormat);
    settings.setValue("window/geometry", saveGeometry());
    QMainWindow::closeEvent(event);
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
    list_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    connect(list_, &QListView::doubleClicked, this, [this] { showExpenseDialog(true); });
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
    auto *view = menuBar()->addMenu(tr("Вид"));
    auto *dark = view->addAction(tr("Тёмная тема"));
    dark->setCheckable(true);
    const QPalette lightPalette = qApp->palette();
    const auto applyTheme = [lightPalette](bool enabled) {
        QPalette colors = lightPalette;
        if (enabled) {
            colors.setColor(QPalette::Window, QColor("#24303d"));
            colors.setColor(QPalette::Base, QColor("#17212b"));
            colors.setColor(QPalette::Button, QColor("#344456"));
            colors.setColor(QPalette::WindowText, QColor("#f2f5f8"));
            colors.setColor(QPalette::Text, QColor("#f2f5f8"));
            colors.setColor(QPalette::ButtonText, QColor("#f2f5f8"));
            colors.setColor(QPalette::Highlight, QColor("#428bd0"));
            colors.setColor(QPalette::HighlightedText, Qt::white);
            colors.setColor(QPalette::Disabled, QPalette::Text, QColor("#99a7b5"));
            colors.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#99a7b5"));
            colors.setColor(QPalette::Disabled, QPalette::WindowText, QColor("#99a7b5"));
        }
        qApp->setPalette(colors);
        QFile sheet(enabled ? ":/assets/dark.qss" : ":/assets/light.qss");
        if (sheet.open(QIODevice::ReadOnly))
            qApp->setStyleSheet(QString::fromUtf8(sheet.readAll()));
    };
    connect(dark, &QAction::toggled, this, [applyTheme](bool enabled) {
        applyTheme(enabled);
        QSettings settings(QDir(expenseDataDirectory()).filePath("settings.ini"), QSettings::IniFormat);
        settings.setValue("window/darkTheme", enabled);
    });
    QSettings settings(QDir(expenseDataDirectory()).filePath("settings.ini"), QSettings::IniFormat);
    if (settings.value("window/darkTheme", false).toBool())
        dark->setChecked(true);
    else
        applyTheme(false);
    auto *help = menuBar()->addMenu(tr("Справка"));

    auto *newExpense = file->addAction(QIcon(QStringLiteral(":/assets/add.svg")),
                                      tr("Новый расход"));
    newExpense->setObjectName(QStringLiteral("newExpenseAction"));
    newExpense->setShortcut(QKeySequence::New);
    connect(newExpense, &QAction::triggered, this, [this] { showExpenseDialog(false); });

    auto *save = file->addAction(QIcon(QStringLiteral(":/assets/save.svg")),
                                 tr("Сохранить расход"));
    save->setObjectName(QStringLiteral("saveExpenseAction"));
    save->setShortcut(QKeySequence::Save);
    connect(save, &QAction::triggered, this, &ExpenseWindow::submitExpense);
    auto *exportAction = file->addAction(tr("Экспорт в JSON…"));
    connect(exportAction, &QAction::triggered, this, [this] {
        auto path = QFileDialog::getSaveFileName(this, tr("Экспорт расходов"),
            QStringLiteral("expenses.json"), tr("JSON (*.json)"));
        if (!path.isEmpty()) {
            if (!path.endsWith(".json", Qt::CaseInsensitive))
                path += ".json";
            if (tracker_->exportJson(path))
                statusBar()->showMessage(tr("JSON сохранён."), 4000);
        }
    });
    auto *importAction = file->addAction(tr("Импорт из JSON…"));
    connect(importAction, &QAction::triggered, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, tr("Импорт расходов"),
            {}, tr("История (*.json *.txt)"));
        if (!path.isEmpty() && QMessageBox::question(this, tr("Импорт"),
                tr("Заменить текущую историю содержимым файла?"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes
                && tracker_->importJson(path))
            statusBar()->showMessage(tr("История импортирована."), 4000);
    });
    file->addSeparator();
    auto *quit = file->addAction(tr("Выход"));
    quit->setShortcut(QKeySequence::Quit);
    connect(quit, &QAction::triggered, this, &QWidget::close);

    auto *remove = expenses->addAction(QIcon(QStringLiteral(":/assets/delete.svg")),
                                       tr("Удалить выбранный расход…"));
    remove->setObjectName(QStringLiteral("removeExpenseAction"));
    remove->setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
    auto *edit = expenses->addAction(tr("Редактировать выбранный расход…"));
    connect(edit, &QAction::triggered, this, [this] { showExpenseDialog(true); });
    connect(remove, &QAction::triggered, this, &ExpenseWindow::removeSelectedExpense);
    const auto updateRemove = [this, remove, edit] {
        const bool selected = list_->selectionModel()->hasSelection();
        remove->setEnabled(selected);
        edit->setEnabled(selected);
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

void ExpenseWindow::showExpenseDialog(bool editing)
{
    const auto selection = list_->selectionModel()->selectedIndexes();
    if (editing && selection.isEmpty())
        return;
    const QPersistentModelIndex selected(editing ? selection.first() : QModelIndex{});
    const Expense initial = editing ? tracker_->expenses().at(selected.row())
                                    : Expense{0, {}, {}, {}, QDate::currentDate()};
    QDialog dialog(this);
    dialog.setWindowTitle(editing ? tr("Редактировать расход") : tr("Новый расход"));
    auto *form = new QFormLayout(&dialog);
    auto *date = new QDateEdit(initial.date.isValid() ? initial.date : QDate::currentDate());
    date->setCalendarPopup(true);
    date->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    auto *title = new QLineEdit(initial.title);
    auto *amount = new QLineEdit(editing ? formatAmount(initial.kopecks).section(u' ', 0, 0)
                                        : QString{});
    auto *category = new QComboBox;
    category->setEditable(true);
    for (int i = 0; i < category_->count(); ++i)
        category->addItem(category_->itemData(i).toString());
    category->setCurrentText(initial.category);
    auto *note = new QPlainTextEdit(initial.note);
    auto *error = new QLabel;
    error->setWordWrap(true);
    form->addRow(tr("Дата"), date);
    form->addRow(tr("Название"), title);
    form->addRow(tr("Сумма, ₽"), amount);
    form->addRow(tr("Категория"), category);
    form->addRow(tr("Комментарий"), note);
    form->addRow(error);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(tracker_, &ExpenseTracker::errorOccurred, error, &QLabel::setText);
    if (!editing)
        connect(tracker_, &ExpenseTracker::expenseAdded, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (!editing) {
            tracker_->addExpense(amount->text(), title->text(), category->currentText(),
                                 note->toPlainText(), date->date());
        } else if (!selected.isValid()) {
            error->setText(tr("Запись изменилась. Откройте её заново."));
        } else if (tracker_->updateExpense(selected, amount->text(), title->text(),
                                           category->currentText(), note->toPlainText(),
                                           date->date())) {
            statusBar()->showMessage(tr("Изменения сохранены."), 4000);
            dialog.accept();
        }
    });
    title->setFocus();
    dialog.resize(420, 270);
    dialog.exec();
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
