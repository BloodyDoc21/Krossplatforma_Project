#include "expensewindow.h"
#include "expensetracker.h"
#include "expensediagnostics.h"

#include <QApplication>
#include <QDebug>

#include <cstring>

int runConsole(int argc, char *argv[]);

int main(int argc, char *argv[])
{
    if (argc > 1 && std::strcmp(argv[1], "--console") == 0)
        return runConsole(argc, argv);

    QApplication app(argc, argv);
    app.setApplicationName("ExpenseTracker");
    QString logError;
    if (!initExpenseDiagnostics(expenseDataDirectory(), logError))
        qWarning().noquote() << logError;
    ExpenseWindow window;
    window.show();
    const auto status = app.exec();
    shutdownExpenseDiagnostics();
    return status;
}
