#pragma once

#include <QList>
#include <QString>
#include <QtGlobal>

struct Expense;

// Reads a complete version-1 document. Entries and total are unchanged on error.
bool readExpenseXml(const QString &path, QList<Expense> &entries, qint64 &total,
                    QString &error);

// Validates the complete snapshot before atomically replacing the destination.
bool writeExpenseXml(const QString &path, const QList<Expense> &entries,
                     QString &error);
