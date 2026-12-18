/************************************************************************
 * Чтение и запись истории расходов в формате XML.
 ***********************************************************************/
#pragma once

#include <QList>
#include <QString>
#include <QtGlobal>

struct Expense;

// Читает XML-документ версии 1 целиком. При ошибке записи и итоговая сумма не меняются.
bool readExpenseXml(const QString &path, QList<Expense> &entries, qint64 &total,
                    QString &error);

// Проверяет все данные перед атомарной заменой файла назначения.
bool writeExpenseXml(const QString &path, const QList<Expense> &entries,
                     QString &error);
