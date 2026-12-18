#include "expenseplatform.h"
#include "expensetracker.h"

#include <QAction>
#include <QApplication>
#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QKeySequence>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QStatusBar>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QUrl>

namespace
{
QString platformName()
{
#if defined(Q_OS_WIN)
    return QStringLiteral("Windows");
#elif defined(Q_OS_LINUX)
    return QStringLiteral("Linux");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("macOS");
#else
    return QStringLiteral("Qt");
#endif
}

// Если системное уведомление недоступно, показывает сообщение в строке состояния.
void notifyWindow(QMainWindow *window)
{
    const QString message = QMainWindow::tr("Трекер расходов работает.");
#if defined(Q_OS_WIN)
    auto *tray = window->findChild<QSystemTrayIcon *>(QStringLiteral("expenseTray"));
    if (tray && tray->isVisible() && QSystemTrayIcon::supportsMessages()) {
        tray->showMessage(QStringLiteral("ExpenseTracker"), message, QSystemTrayIcon::Information);
        return;
    }
#elif defined(Q_OS_LINUX)
    // Работает и в окружениях Linux без службы уведомлений или системного трея.
    qInfo().noquote() << QStringLiteral("[ExpenseTracker] Linux:") << message;
#endif
    window->statusBar()->showMessage(message, 5000);
}

#if defined(Q_OS_WIN)
// Разрешает скрыть окно только при доступном трее, из которого пользователь сможет его вернуть.
void createTray(QMainWindow *window, QMenu *platform)
{
    auto *hide = platform->addAction(QMainWindow::tr("Свернуть в трей"));
    hide->setObjectName(QStringLiteral("expenseMinimizeToTray"));
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        hide->setEnabled(false);
        hide->setToolTip(QMainWindow::tr("Системный трей недоступен."));
        return;
    }

    auto *tray = new QSystemTrayIcon(window);
    tray->setObjectName(QStringLiteral("expenseTray"));
    const QIcon icon = window->windowIcon();
    tray->setIcon(icon.isNull() ? window->style()->standardIcon(QStyle::SP_ComputerIcon) : icon);
    tray->setToolTip(QStringLiteral("ExpenseTracker"));

    auto *menu = new QMenu(window);
    QAction *show = menu->addAction(QMainWindow::tr("Показать окно"));
    QAction *exit = menu->addAction(QMainWindow::tr("Выход"));
    tray->setContextMenu(menu);
    // Меню принадлежит окну. Отсоединяем его перед удалением окна или значка системного трея.
    QObject::connect(menu, &QObject::destroyed, tray, [tray] { tray->setContextMenu(nullptr); });

    const auto restore = [window] {
        window->setWindowState(window->windowState() & ~Qt::WindowMinimized);
        window->show();
        window->raise();
        window->activateWindow();
    };
    QObject::connect(hide, &QAction::triggered, window, [window, tray] {
        if (!QSystemTrayIcon::isSystemTrayAvailable()) {
            window->statusBar()->showMessage(QMainWindow::tr("Системный трей недоступен."), 5000);
            return;
        }
        tray->show();
        window->hide();
    });
    QObject::connect(show, &QAction::triggered, window, restore);
    QObject::connect(tray, &QSystemTrayIcon::activated, window,
                     [restore](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
            restore();
    });
    QObject::connect(exit, &QAction::triggered, window, [window, tray] {
        if (window->close()) {
            tray->hide();
            QApplication::quit();
        }
    });
}
#endif
} // namespace

void enableExpensePlatform(QMainWindow *window)
{
    if (!window || window->findChild<QMenu *>(QStringLiteral("expensePlatformMenu")))
        return;

    auto *tools = window->findChild<QMenu *>(QStringLiteral("expenseToolsMenu"));
    auto *platform = tools ? tools->addMenu(QMainWindow::tr("Платформа"))
                           : window->menuBar()->addMenu(QMainWindow::tr("Платформа"));
    platform->setObjectName(QStringLiteral("expensePlatformMenu"));
    auto *caption = platform->addAction(platformName());
    caption->setEnabled(false);

    auto *open = platform->addAction(QMainWindow::tr("Открыть папку данных"));
    open->setObjectName(QStringLiteral("expenseRevealDataDirectory"));
    open->setShortcut(QKeySequence(QKeySequence::Open));
    QObject::connect(open, &QAction::triggered, window, [window] {
        const QString path = QDir(expenseDataDirectory()).absolutePath();
        if (!QFileInfo(path).isDir() || !QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
            window->statusBar()->showMessage(
                QMainWindow::tr("Не удалось открыть папку данных: %1")
                    .arg(QDir::toNativeSeparators(path)),
                6500);
        }
    });
    auto *notification = platform->addAction(QMainWindow::tr("Проверить уведомление"));
    notification->setObjectName(QStringLiteral("expensePlatformNotice"));
    QObject::connect(notification, &QAction::triggered, window, [window] { notifyWindow(window); });

#if defined(Q_OS_WIN)
    platform->addSeparator();
    createTray(window, platform);
#endif
}
