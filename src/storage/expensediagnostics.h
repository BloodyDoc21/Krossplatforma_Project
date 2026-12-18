#pragma once

#include <QString>

// Initializes the privacy-filtered rotating Qt log in the supplied directory.
// The directory is not included in persisted log records.
bool initExpenseDiagnostics(const QString &dataDirectory, QString &error);

// Accepts only predefined action codes. Never pass an expense or user text.
void logExpenseAction(const QString &action, bool ok);

// Restores Qt's previous message handler and closes the diagnostics scope.
void shutdownExpenseDiagnostics();
