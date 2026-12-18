/************************************************************************
 * Диаграмма сумм расходов по категориям.
 ***********************************************************************/
#pragma once
#include <QList>
#include <QPair>
#include <QWidget>
#include <QThread>

class ExpenseTracker;
class QVariantAnimation;

// Строит диаграмму сумм по категориям для всей истории, независимо от фильтра списка.
class ExpenseChart : public QWidget
{
public:
    explicit ExpenseChart(ExpenseTracker *model, QWidget *parent = nullptr);
    ~ExpenseChart() override;

protected:
    void paintEvent(QPaintEvent *) override;

private:
    using Bars = QList<QPair<QString, qint64>>;
    void refresh(bool animate);
    void showBars(Bars bars, bool animate);
    QThread thread_;
    QObject *worker_ = nullptr;
    bool running_ = false;
    bool pending_ = false;
    bool pendingAnimation_ = false;
    ExpenseTracker *model_;
    QVariantAnimation *animation_;
    QList<QPair<QString, qint64>> bars_;
    qreal progress_ = 1;
};
