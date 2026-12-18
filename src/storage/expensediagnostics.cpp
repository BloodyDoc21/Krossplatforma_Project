#include "expensediagnostics.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QMutex>
#include <QStringView>

#include <cstdio>

namespace {
Q_LOGGING_CATEGORY(expenseAudit, "expense.audit")
constexpr qint64 maxLogBytes = 128 * 1024;

// Общие настройки журнала; мьютекс защищает их и запись из нескольких потоков.
struct State {
    QMutex mutex;
    QString path;
    QtMessageHandler previous = nullptr;
    bool enabled = false;
};
State &state()
{
    // Qt may issue messages from a worker thread during static teardown.
    static State *const value = new State;
    return *value;
}

// Одна операция для журнала. Флаг persisted не даёт записать её дважды.
struct Action {
    const char *code;
    bool ok;
    bool persisted = false;
};
thread_local Action *activeAction = nullptr;

const char *knownCode(QStringView code)
{
    static const char *const codes[] = {
        "add", "update", "remove", "clear", "load", "import_json", "export_json",
        "import_csv", "export_csv", "import_xml", "export_xml", "diagnostics"
    };
    for (const char *candidate : codes) {
        if (code == QLatin1String(candidate))
            return candidate;
    }
    return nullptr;
}

bool safeLogPath(const QString &path)
{
    QFileInfo info(path);
    return !info.isSymLink() && (!info.exists() || info.isFile());
}

bool openLog(QFile &file, const QString &path)
{
    if (!safeLogPath(path))
        return false;
    file.setFileName(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append))
        return false;
    return true;
}

// Перед переполнением переносит журнал в файл .1; отметка об успехе ставится только после записи.
void persist(State &s, Action &action)
{
    if (!s.enabled || action.persisted)
        return;

    // Built from constants plus time, never from the Qt message or its context.
    const auto timestamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs).toLatin1();
    const QByteArray line = timestamp + (action.ok ? " [INFO] " : " [WARN] ")
                          + action.code + (action.ok ? " ok\n" : " failed\n");
    QFile file;
    if (!openLog(file, s.path))
        return;
    if (file.size() + line.size() > maxLogBytes) {
        file.close();
        const auto backup = s.path + QStringLiteral(".1");
        if (!safeLogPath(backup) || (QFileInfo::exists(backup) && !QFile::remove(backup))
            || !QFile::rename(s.path, backup) || !openLog(file, s.path)) {
            return;
        }
    }
    if (file.write(line) == line.size() && file.flush())
        action.persisted = true;
}

// В файл попадают только собственные события аудита, посторонние сообщения остаются в консоли.
void expenseHandler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    QtMessageHandler previous = nullptr;
    {
        auto &s = state();
        QMutexLocker lock(&s.mutex);
        previous = s.previous;
        if (activeAction && context.category
            && QByteArrayView(context.category) == QByteArrayView("expense.audit")) {
            persist(s, *activeAction);
        }
    }

    // Do not call Qt logging recursively. External diagnostic text is only
    // passed through to the existing console handler, never to the log file.
    if (previous && previous != expenseHandler)
        previous(type, context, message);
    else {
        const auto console = qFormatLogMessage(type, context, message).toLocal8Bit();
        if (!console.isEmpty()) {
            std::fwrite(console.constData(), 1, static_cast<size_t>(console.size()), stderr);
            std::fputc('\n', stderr);
            std::fflush(stderr);
        }
    }
}
}  // namespace

bool initExpenseDiagnostics(const QString &dataDirectory, QString &error)
{
    error.clear();
    auto &s = state();
    QMutexLocker lock(&s.mutex);
    if (dataDirectory.trimmed().isEmpty()) {
        error = QStringLiteral("Не задан каталог журнала.");
        return false;
    }
    const auto path = QDir(dataDirectory).absoluteFilePath(QStringLiteral("expense-actions.log"));
    if (s.enabled) {
        if (s.path == path)
            return true;
        error = QStringLiteral("Журнал уже открыт в другом каталоге.");
        return false;
    }
    if (!QDir().mkpath(dataDirectory)) {
        error = QStringLiteral("Не удалось создать каталог журнала.");
        return false;
    }
    // A symlink or a file accessible for reading but not appending is not a
    // valid sink. Limit verification to the configured per-user directory.
    QFile probe;
    if (!openLog(probe, path)) {
        error = QStringLiteral("Не удалось открыть журнал диагностики.");
        return false;
    }
    probe.close();
    s.path = path;
    s.enabled = true;
    s.previous = qInstallMessageHandler(expenseHandler);
    return true;
}

void logExpenseAction(const QString &action, bool ok)
{
    const auto *code = knownCode(action);
    if (!code)
        return;

    Action event{code, ok};
    Action *const outer = activeAction;
    activeAction = &event;
    if (ok)
        qCInfo(expenseAudit, "%s ok", code);
    else
        qCWarning(expenseAudit, "%s failed", code);
    activeAction = outer;

    // A Qt logging rule can turn off the category in the console; the fixed
    // diagnostic record should still be written if diagnostics were enabled.
    if (!event.persisted) {
        auto &s = state();
        QMutexLocker lock(&s.mutex);
        persist(s, event);
    }
}

void shutdownExpenseDiagnostics()
{
    auto &s = state();
    QMutexLocker lock(&s.mutex);
    if (!s.enabled)
        return;
    s.enabled = false;
    qInstallMessageHandler(s.previous);
}
