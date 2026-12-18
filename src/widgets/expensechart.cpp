#include "expensechart.h"
#include "expensetracker.h"
#include <QMap>
#include <QPainter>
#include <QVariantAnimation>

#include <algorithm>
#include <utility>

ExpenseChart::ExpenseChart(ExpenseTracker *model, QWidget *parent)
    : QWidget(parent), model_(model), animation_(new QVariantAnimation(this))
{
    setMinimumSize(320, 175);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    animation_->setDuration(320);
    animation_->setStartValue(0.0);
    animation_->setEndValue(1.0);
    animation_->setEasingCurve(QEasingCurve::OutCubic);
    connect(animation_, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        progress_ = value.toReal();
        update();
    });
    connect(model_, &ExpenseTracker::rowsInserted, this, [this] { refresh(true); });
    connect(model_, &ExpenseTracker::rowsRemoved, this, [this] { refresh(true); });
    connect(model_, &ExpenseTracker::modelReset, this, [this] { refresh(true); });
    connect(model_, &ExpenseTracker::dataChanged, this, [this] { refresh(false); });
    worker_ = new QObject;
    worker_->moveToThread(&thread_);
    connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
    thread_.start();
    refresh(false);
}

ExpenseChart::~ExpenseChart()
{
    thread_.quit();
    thread_.wait();
}

// Рабочий поток получает копию списка. Модель и виджет остаются в GUI.
void ExpenseChart::refresh(bool animate)
{
    // Пока идёт расчёт, несколько изменений истории достаточно объединить в один повторный расчёт.
    if (running_) {
        pending_ = true;
        pendingAnimation_ |= animate;
        return;
    }
    running_ = true;
    const auto snapshot = model_->expenses();
    const auto unnamed = tr("Без категории");
    const auto explicitName = tr("«%1»").arg(unnamed);
    QMetaObject::invokeMethod(worker_, [this, snapshot, unnamed, explicitName, animate] {
        QMap<QString, qint64> totals;
        for (const auto &expense : snapshot)
            totals[expense.category] += expense.kopecks;
        Bars bars;
        for (auto it = totals.cbegin(); it != totals.cend(); ++it) {
            const auto &name = it.key();
            const auto label = name.isEmpty() ? unnamed : name == unnamed ? explicitName : name;
            bars.append({label, it.value()});
        }
        std::stable_sort(bars.begin(), bars.end(), [](const auto &a, const auto &b) {
            return a.second > b.second;
        });
        QMetaObject::invokeMethod(this, [this, bars = std::move(bars), animate] () mutable {
            running_ = false;
            if (pending_) {
                pending_ = false;
                const bool shouldAnimate = std::exchange(pendingAnimation_, false);
                refresh(shouldAnimate || animate);
            } else {
                showBars(std::move(bars), animate);
            }
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

void ExpenseChart::showBars(Bars bars, bool animate)
{
    bars_ = std::move(bars);
    animation_->stop();
    progress_ = animate ? 0 : 1;
    if (animate)
        animation_->start();
    update();
}

// Масштаб задаёт наибольшая сумма; по высоте оставляем место для подписи о скрытых категориях.
void ExpenseChart::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), palette().base());
    painter.setPen(palette().text().color());
    painter.setOpacity(progress_);
    const QRect area = rect().adjusted(12, 10, -12, -10);
    if (bars_.isEmpty()) {
        painter.drawText(area, Qt::AlignCenter, tr("Добавьте расход, чтобы построить диаграмму"));
        return;
    }
    const int rowHeight = qMax(fontMetrics().height() + 6, 25);
    const int capacity = qMax(1, area.height() / rowHeight - 1);
    const int count = qMin(capacity, int(bars_.size()));
    const int labelWidth = area.width() / 4;
    int amountWidth = 0;
    for (int i = 0; i < count; ++i)
        amountWidth = qMax(amountWidth, fontMetrics().horizontalAdvance(formatAmount(bars_[i].second)));
    const int barWidth = qMax(0, area.width() - labelWidth - amountWidth - 16);
    for (int i = 0; i < count; ++i) {
        const auto &bar = bars_[i];
        const int y = area.top() + i * rowHeight;
        painter.drawText(QRect(area.left(), y, labelWidth, rowHeight),
                         Qt::AlignVCenter,
                         fontMetrics().elidedText(bar.first, Qt::ElideRight, labelWidth - 4));
        const qreal fraction = qreal(bar.second) / qreal(bars_.first().second);
        const QRectF column(area.left() + labelWidth, y + 5,
                            barWidth * fraction * progress_, rowHeight - 10);
        painter.fillRect(column, palette().highlight());
        painter.drawText(QRect(area.right() - amountWidth, y, amountWidth, rowHeight),
                         Qt::AlignRight | Qt::AlignVCenter, formatAmount(bar.second));
    }
    if (count < bars_.size())
        painter.drawText(QRect(area.left(), area.top() + count * rowHeight, area.width(), rowHeight),
                         Qt::AlignVCenter, tr("Ещё категорий: %1").arg(bars_.size() - count));
}
