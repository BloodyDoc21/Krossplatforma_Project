/************************************************************************
 * Запись результата операции с расходами в журнал.
 ***********************************************************************/
#pragma once

#include "expensediagnostics.h"

// Сохраняет код операции и итог даже при раннем возврате. Данные не принимает.
class ExpenseAudit
{
public:
    explicit ExpenseAudit(const char *code) : m_code(code) {}
    ExpenseAudit(const ExpenseAudit &) = delete;
    ExpenseAudit &operator=(const ExpenseAudit &) = delete;
    ~ExpenseAudit() { logExpenseAction(QString::fromLatin1(m_code), m_ok); }
    void success() { m_ok = true; }
    bool result(bool ok) { m_ok = ok; return ok; }

private:
    const char *m_code;
    bool m_ok = false;
};
