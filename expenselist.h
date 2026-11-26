#pragma once

#include <QListView>

class ExpenseList : public QListView
{
    Q_OBJECT

public:
    ExpenseList(QAbstractItemModel *model, QWidget *parent);
    ~ExpenseList() override;

    int currentRow() const;
    void nextExpense();
    void randomExpense();
    void blinkHighlight();
    void restoreHighlight();
    void selectExpense(int row);

signals:
    void expenseSelected(const QString &text);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    int count() const;
    void announceSelection();
};
