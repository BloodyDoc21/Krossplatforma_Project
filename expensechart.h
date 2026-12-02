#pragma once
#include <QList>
#include <QPair>
#include <QWidget>

class ExpenseTracker;
class QVariantAnimation;

class ExpenseChart : public QWidget
{
public:
    explicit ExpenseChart(ExpenseTracker *model, QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    void refresh(bool animate);
    ExpenseTracker *model_;
    QVariantAnimation *animation_;
    QList<QPair<QString, qint64>> bars_;
    qreal progress_ = 1;
};
