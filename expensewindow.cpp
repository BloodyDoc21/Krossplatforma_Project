#include "expensechart.h"
#include "expensewindow.h"
#include "expensetracker.h"
#include "peersdialog.h"
#include "ratesdialog.h"
#include "expensexml.h"
#include "expensediagnostics.h"
#include "expenseplatform.h"

#include <QAction>
#include <QApplication>
#include <QCalendarWidget>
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
#include <QProgressDialog>
#include <QPushButton>
#include <QResizeEvent>
#include <QRegularExpressionValidator>
#include <QSet>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QStatusBar>
#include <QStyle>
#include <QTextCharFormat>
#include <QToolBar>
#include <QThread>
#include <QVBoxLayout>
#include <memory>
#include <utility>

namespace {

void styleCalendarWeekends(QDateEdit *edit)
{
    auto *calendar = edit->calendarWidget();
    if (!calendar)
        return;

    // The calendar supplies its own red for weekends instead of using the
    // palette's text role. Choose a readable red against the actual surface.
    const bool dark = edit->palette().base().color().lightness() < 128;
    QTextCharFormat weekend;
    weekend.setForeground(QColor(dark ? "#fca5a5" : "#a62632"));
    calendar->setWeekdayTextFormat(Qt::Saturday, weekend);
    calendar->setWeekdayTextFormat(Qt::Sunday, weekend);
}

// Фильтр изменяет только представление, а не сохранённую историю расходов.
class HistoryFilter final : public QSortFilterProxyModel
{
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

    void setCriteria(const QString &query, const QVariant &category)
    {
        m_query = query.trimmed();
        m_category = category;
        invalidateFilter();
    }

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override
    {
        if (parent.isValid())
            return false;
        const auto *tracker = qobject_cast<const ExpenseTracker *>(sourceModel());
        if (!tracker || row < 0 || row >= tracker->expenses().size())
            return false;
        const auto &entry = tracker->expenses().at(row);
        if (m_category.isValid() && entry.category != m_category.toString())
            return false;
        if (m_query.isEmpty())
            return true;
        const auto includes = [this](const QString &field) {
            return field.contains(m_query, Qt::CaseInsensitive);
        };
        return includes(entry.title) || includes(entry.category) || includes(entry.note)
            || includes(entry.date.toString(Qt::ISODate))
            || includes(entry.date.toString(QStringLiteral("dd.MM.yyyy")));
    }

private:
    QString m_query;
    QVariant m_category;
};

} // namespace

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
    auto *chart = new QDockWidget(tr("Все расходы по категориям"), this);
    chart->setFeatures(QDockWidget::NoDockWidgetFeatures);
    chart->setWidget(new ExpenseChart(tracker_, chart));
    addDockWidget(Qt::BottomDockWidgetArea, chart);
    setupActions();
    enableExpensePlatform(this);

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

    const auto refreshHistory = [this] {
        updateHistoryCategories();
        updateSummary();
    };
    connect(tracker_, &ExpenseTracker::rowsInserted, this, refreshHistory);
    connect(tracker_, &ExpenseTracker::rowsRemoved, this, refreshHistory);
    connect(tracker_, &ExpenseTracker::modelReset, this, refreshHistory);
    connect(tracker_, &ExpenseTracker::dataChanged, this, refreshHistory);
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
    refreshHistory();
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
    date_->setDateRange(QDate(1, 1, 1), QDate(9999, 12, 31));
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
    amount_->setValidator(new QRegularExpressionValidator(expenseAmountPattern(), amount_));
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
    auto *filters = new QHBoxLayout;
    historySearch_ = new QLineEdit(group);
    historySearch_->setObjectName(QStringLiteral("historySearch"));
    historySearch_->setAccessibleName(tr("Поиск по истории"));
    historySearch_->setPlaceholderText(tr("Поиск по истории"));
    historySearch_->setClearButtonEnabled(true);
    historyCategory_ = new QComboBox(group);
    historyCategory_->setObjectName(QStringLiteral("historyCategory"));
    historyCategory_->setAccessibleName(tr("Категория истории"));
    historyCategory_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    historyCategory_->setMinimumContentsLength(tr("Все категории").size() + 2);
    filters->addWidget(historySearch_, 1);
    filters->addWidget(historyCategory_);
    layout->addLayout(filters);
    auto *proxy = new HistoryFilter(group);
    proxy->setSourceModel(tracker_);
    historyFilter_ = proxy;
    list_ = new QListView(group);
    list_->setObjectName(QStringLiteral("expenses"));
    list_->setModel(proxy);
    list_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    connect(list_, &QListView::doubleClicked, this, [this] { showExpenseDialog(true); });
    layout->addWidget(list_, 1);

    summary_ = new QLabel(group);
    summary_->setObjectName(QStringLiteral("historySummary"));
    layout->addWidget(summary_);
    const auto refresh = [this, proxy] {
        proxy->setCriteria(historySearch_->text(), historyCategory_->currentData());
        updateSummary();
    };
    connect(historySearch_, &QLineEdit::textChanged, this, refresh);
    connect(historyCategory_, qOverload<int>(&QComboBox::currentIndexChanged), this, refresh);
    return group;
}

// Пользовательские категории тоже доступны для фильтра; выбор сохраняется при правках.
void ExpenseWindow::updateHistoryCategories()
{
    const QVariant previous = historyCategory_->currentData();
    QSet<QString> categories;
    for (const auto &expense : tracker_->expenses())
        categories.insert(expense.category);
    QStringList names = categories.values();
    names.sort(Qt::CaseInsensitive);
    const QSignalBlocker blocked(historyCategory_);
    historyCategory_->clear();
    historyCategory_->addItem(tr("Все категории"));
    const auto unnamed = tr("Без категории");
    for (const auto &name : names) {
        const auto label = name.isEmpty() ? unnamed : name == unnamed ? tr("«%1»").arg(name) : name;
        historyCategory_->addItem(label, name);
    }
    const auto next = previous.isValid() ? historyCategory_->findData(previous) : 0;
    historyCategory_->setCurrentIndex(qMax(0, next));
    static_cast<HistoryFilter *>(historyFilter_)->setCriteria(
        historySearch_->text(), historyCategory_->currentData());
}

QModelIndex ExpenseWindow::selectedExpense() const
{
    const auto selected = list_->selectionModel()->selectedIndexes();
    return selected.isEmpty() ? QModelIndex{} : historyFilter_->mapToSource(selected.first());
}

void ExpenseWindow::setupActions()
{
    auto *file = menuBar()->addMenu(tr("Файл"));
    auto *expenses = menuBar()->addMenu(tr("Расходы"));
    auto *view = menuBar()->addMenu(tr("Вид"));
    auto *dark = view->addAction(tr("Тёмная тема"));
    dark->setCheckable(true);
    dark->setObjectName(QStringLiteral("darkThemeAction"));
    static const QString lightStyle = qApp->style()->objectName();
    static const QPalette lightPalette = qApp->palette();
    const auto applyTheme = [this](bool enabled) {
        // Native styles can paint light control backgrounds even when the
        // palette supplies light text. Fusion respects our dark palette.
        qApp->setStyleSheet(QString{});
        const QString style = enabled ? QStringLiteral("Fusion") : lightStyle;
        if (qApp->style()->objectName().compare(style, Qt::CaseInsensitive) != 0)
            QApplication::setStyle(style);

        QPalette colors = lightPalette;
        if (enabled) {
            colors.setColor(QPalette::Window, QColor("#24303d"));
            colors.setColor(QPalette::Base, QColor("#17212d"));
            colors.setColor(QPalette::AlternateBase, QColor("#202b38"));
            colors.setColor(QPalette::Button, QColor("#34465b"));
            colors.setColor(QPalette::ToolTipBase, QColor("#29384a"));
            colors.setColor(QPalette::WindowText, QColor("#f1f5f9"));
            colors.setColor(QPalette::Text, QColor("#f1f5f9"));
            colors.setColor(QPalette::ButtonText, QColor("#f1f5f9"));
            colors.setColor(QPalette::ToolTipText, QColor("#f1f5f9"));
            colors.setColor(QPalette::PlaceholderText, QColor("#aab8ca"));
            colors.setColor(QPalette::Highlight, QColor("#2f5e91"));
            colors.setColor(QPalette::HighlightedText, Qt::white);
            colors.setColor(QPalette::Link, QColor("#9bd0ff"));
            colors.setColor(QPalette::LinkVisited, QColor("#d7baff"));
            colors.setColor(QPalette::Disabled, QPalette::Text, QColor("#aab8ca"));
            colors.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#aab8ca"));
            colors.setColor(QPalette::Disabled, QPalette::WindowText, QColor("#aab8ca"));
        }
        qApp->setPalette(colors);
        QFile sheet(enabled ? ":/assets/dark.qss" : ":/assets/light.qss");
        if (sheet.open(QIODevice::ReadOnly))
            qApp->setStyleSheet(QString::fromUtf8(sheet.readAll()));
        styleCalendarWeekends(date_);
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
    auto *exportAction = file->addAction(tr("Экспорт истории…"));
    connect(exportAction, &QAction::triggered, this, [this] {
        const auto jsonFilter = tr("JSON (*.json)");
        const auto xmlFilter = tr("XML (*.xml)");
        QString selectedFilter;
        auto path = QFileDialog::getSaveFileName(this, tr("Экспорт расходов"),
            QStringLiteral("expenses"), jsonFilter + ";;" + xmlFilter, &selectedFilter);
        if (path.isEmpty())
            return;
        const bool xml = !path.endsWith(".json", Qt::CaseInsensitive)
            && (path.endsWith(".xml", Qt::CaseInsensitive) || selectedFilter == xmlFilter);
        const auto extension = xml ? QStringLiteral(".xml") : QStringLiteral(".json");
        if (!path.endsWith(extension, Qt::CaseInsensitive))
            path += extension;
        if (xml ? tracker_->exportXml(path) : tracker_->exportJson(path))
            statusBar()->showMessage(tr("История экспортирована."), 4000);
    });
    auto *importAction = file->addAction(tr("Импорт истории…"));
    connect(importAction, &QAction::triggered, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, tr("Импорт расходов"),
            {}, tr("История (*.json *.xml *.txt)"));
        if (path.isEmpty())
            return;
        if (path.endsWith(".xml", Qt::CaseInsensitive)) {
            startXmlImport(path);
            return;
        }
        const auto confirmedHistory = tracker_->expenses();
        if (QMessageBox::question(this, tr("Импорт"),
                tr("Заменить текущую историю содержимым файла?"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes
                && tracker_->importJson(path, confirmedHistory))
            statusBar()->showMessage(tr("История импортирована."), 4000);
    });
    file->addSeparator();
    auto *quit = file->addAction(tr("Выход"));
    quit->setShortcut(QKeySequence::Quit);
    connect(quit, &QAction::triggered, this, &QWidget::close);

    auto *tools = menuBar()->addMenu(tr("Инструменты"));
    tools->setObjectName(QStringLiteral("expenseToolsMenu"));
    auto *peers = tools->addAction(tr("Другой трекер в локальной сети…"));
    peers->setObjectName(QStringLiteral("expensePeersAction"));
    connect(peers, &QAction::triggered, this, [this] { showExpensePeers(this); });
    auto *rates = tools->addAction(tr("Курсы валют…"));
    rates->setObjectName(QStringLiteral("expenseRatesAction"));
    connect(rates, &QAction::triggered, this, [this] { showExpenseRates(this); });

    auto *remove = expenses->addAction(QIcon(QStringLiteral(":/assets/delete.svg")),
                                       tr("Удалить выбранный расход…"));
    remove->setObjectName(QStringLiteral("removeExpenseAction"));
    remove->setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
    auto *edit = expenses->addAction(tr("Редактировать выбранный расход…"));
    auto *find = expenses->addAction(tr("Поиск по истории"));
    find->setShortcut(QKeySequence::Find);
    connect(find, &QAction::triggered, historySearch_, [this] {
        historySearch_->setFocus();
        historySearch_->selectAll();
    });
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
    const auto source = selectedExpense();
    if (editing && !source.isValid())
        return;
    const QPersistentModelIndex selected(editing ? source : QModelIndex{});
    const Expense initial = editing ? tracker_->expenses().at(selected.row())
                                    : Expense{0, {}, {}, {}, QDate::currentDate()};
    QDialog dialog(this);
    dialog.setWindowTitle(editing ? tr("Редактировать расход") : tr("Новый расход"));
    auto *form = new QFormLayout(&dialog);
    auto *date = new QDateEdit;
    date->setDateRange(QDate(1, 1, 1), QDate(9999, 12, 31));
    date->setDate(initial.date.isValid() ? initial.date : QDate::currentDate());
    date->setCalendarPopup(true);
    styleCalendarWeekends(date);
    date->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    auto *title = new QLineEdit(initial.title);
    auto *amount = new QLineEdit(editing ? formatAmount(initial.kopecks).section(u' ', 0, 0)
                                        : QString{});
    amount->setValidator(new QRegularExpressionValidator(expenseAmountPattern(), amount));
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
    const QPersistentModelIndex selected(selectedExpense());
    if (!selected.isValid())
        return;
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

// Разбор большого файла не блокирует окно и не меняет БД до подтверждения.
void ExpenseWindow::startXmlImport(const QString &path)
{
    struct Result { QList<Expense> rows; qint64 total = 0; QString error; bool ok = false; };
    const auto result = std::make_shared<Result>();
    const auto confirmedHistory = tracker_->expenses();
    auto *progress = new QProgressDialog(tr("Проверяю файл XML…"), QString(), 0, 0, this);
    progress->setWindowModality(Qt::WindowModal);
    progress->setCancelButton(nullptr);
    progress->setMinimumDuration(0);
    auto *thread = QThread::create([path, result] {
        result->ok = readExpenseXml(path, result->rows, result->total, result->error);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    connect(thread, &QThread::finished, this, [this, progress, result, confirmedHistory] {
        progress->hide();
        progress->deleteLater();
        if (!result->ok) {
            logExpenseAction(QStringLiteral("import_xml"), false);
            QMessageBox::warning(this, tr("Не удалось импортировать XML"), result->error);
            return;
        }
        const auto answer = QMessageBox::question(this, tr("Импорт XML"),
            tr("В файле записей: %1. Заменить ими всю сохранённую историю?")
                .arg(result->rows.size()),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer == QMessageBox::Yes
            && tracker_->replaceFromXml(std::move(result->rows), result->total, confirmedHistory))
            statusBar()->showMessage(tr("История импортирована."), 4000);
    });
    progress->show();
    thread->start();
}

void ExpenseWindow::updateSummary()
{
    const int shown = historyFilter_->rowCount();
    if (shown == tracker_->rowCount()) {
        summary_->setText(tr("Записей: %1  ·  Итого: %2")
                              .arg(shown).arg(formatAmount(tracker_->total())));
        return;
    }
    qint64 subtotal = 0;
    for (int row = 0; row < shown; ++row) {
        const auto source = historyFilter_->mapToSource(historyFilter_->index(row, 0));
        if (source.isValid())
            subtotal += tracker_->expenses().at(source.row()).kopecks;
    }
    summary_->setText(tr("Показано: %1 из %2  ·  По фильтру: %3")
                          .arg(shown).arg(tracker_->rowCount()).arg(formatAmount(subtotal)));
}
