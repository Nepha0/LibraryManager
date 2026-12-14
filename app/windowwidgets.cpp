#include <QLineEdit>
#include "windowwidgets.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QEasingCurve>
#include <QFile>
#include <QFontMetrics>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHelpEvent>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QShowEvent>
#include <QStackedWidget>
#include <QSvgRenderer>
#include <QTableWidget>
#include <QTimer>
#include <QToolTip>
#include <QVariantAnimation>
#include <QVBoxLayout>

namespace WindowWidgets {

namespace {
QFont makeBadgeFont(const QFont &base)
{
    QFont font = base;
    font.setWeight(QFont::DemiBold);
    font.setPixelSize(12);
    return font;
}

bool resolveBadgeColors(const QString &text, QColor *bg, QColor *fg)
{
    if (text == QStringLiteral("可借") || text == QStringLiteral("在馆") ||
        text == QStringLiteral("在馆可借") || text == QStringLiteral("在架") ||
        text == QStringLiteral("正常") || text == QStringLiteral("启用") ||
        text == QStringLiteral("已归还") || text == QStringLiteral("已完成") ||
        text == QStringLiteral("有效")) {
        *bg = QColor(QStringLiteral("#DCFCE7"));
        *fg = QColor(QStringLiteral("#166534"));
        return true;
    }
    if (text == QStringLiteral("已借出") || text == QStringLiteral("借出") ||
        text == QStringLiteral("借阅中") || text == QStringLiteral("未归还") ||
        text == QStringLiteral("待取") || text == QStringLiteral("待取书") ||
        text == QStringLiteral("预约保留") || text == QStringLiteral("预约保留待取") ||
        text == QStringLiteral("排队中") || text == QStringLiteral("维修中")) {
        *bg = QColor(QStringLiteral("#E0F2FE"));
        *fg = QColor(QStringLiteral("#0369A1"));
        return true;
    }
    if (text == QStringLiteral("逾期") || text == QStringLiteral("已逾期") ||
        text == QStringLiteral("遗失") || text == QStringLiteral("遗失报损") ||
        text == QStringLiteral("停用") || text == QStringLiteral("已取消") ||
        text == QStringLiteral("已过期") || text == QStringLiteral("已失效") ||
        text == QStringLiteral("下架") || text == QStringLiteral("已下架")) {
        *bg = QColor(QStringLiteral("#FEE2E2"));
        *fg = QColor(QStringLiteral("#991B1B"));
        return true;
    }
    return false;
}
} // namespace

StatusBadgeDelegate::StatusBadgeDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

void StatusBadgeDelegate::paint(QPainter *painter,
                                const QStyleOptionViewItem &option,
                                const QModelIndex &index) const
{
    const QString text = index.data(Qt::DisplayRole).toString().trimmed();
    QColor bg;
    QColor fg;
    if (!resolveBadgeColors(text, &bg, &fg)) {
        QStyledItemDelegate::paint(painter, option, index);
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    if (option.state & QStyle::State_Selected) {
        painter->fillRect(option.rect, option.palette.highlight());
    }

    const QFont font = makeBadgeFont(option.font);
    const QFontMetrics fm(font);
    const int availW = qMax(0, option.rect.width() - 12);
    const int pillW = qMin(availW, fm.horizontalAdvance(text) + 22);
    const int pillH = 24;
    const QRect pillRect(option.rect.x() + 6,
                         option.rect.y() + (option.rect.height() - pillH) / 2,
                         pillW, pillH);

    painter->setPen(Qt::NoPen);
    painter->setBrush(bg);
    painter->drawRoundedRect(pillRect, pillH / 2.0, pillH / 2.0);

    painter->setPen(fg);
    painter->setFont(font);
    const QString drawn = fm.elidedText(text, Qt::ElideRight, qMax(8, pillW - 12));
    painter->drawText(pillRect, Qt::AlignCenter, drawn);
    painter->restore();
}

QSize StatusBadgeDelegate::sizeHint(const QStyleOptionViewItem &option,
                                    const QModelIndex &index) const
{
    const QSize base = QStyledItemDelegate::sizeHint(option, index);
    const QString text = index.data(Qt::DisplayRole).toString().trimmed();
    QColor bg;
    QColor fg;
    if (!resolveBadgeColors(text, &bg, &fg)) {
        return base;
    }
    const QFontMetrics fm(makeBadgeFont(option.font));
    return QSize(fm.horizontalAdvance(text) + 34, qMax(base.height(), 36));
}

bool StatusBadgeDelegate::helpEvent(QHelpEvent *event, QAbstractItemView *view,
                                    const QStyleOptionViewItem &option,
                                    const QModelIndex &index)
{
    if (event->type() == QEvent::ToolTip && view && index.isValid()) {
        const QString explicitTip = index.data(Qt::ToolTipRole).toString();
        if (!explicitTip.isEmpty()) {
            QToolTip::showText(event->globalPos(), explicitTip, view);
            return true;
        }
        const QString text = index.data(Qt::DisplayRole).toString();
        if (!text.isEmpty()) {
            QColor bg;
            QColor fg;
            const bool isBadge = resolveBadgeColors(text.trimmed(), &bg, &fg);
            const QFontMetrics fm(isBadge ? makeBadgeFont(option.font) : option.font);
            const int margin = isBadge ? 34 : 18;
            if (text.contains(QLatin1Char('\n')) ||
                fm.horizontalAdvance(text) > qMax(0, option.rect.width() - margin)) {
                QToolTip::showText(event->globalPos(), text, view);
                return true;
            }
        }
        QToolTip::hideText();
        return true;
    }
    return QStyledItemDelegate::helpEvent(event, view, option, index);
}

ToastNotification::ToastNotification(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("toastNotification"));
    hide();

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(18, 10, 18, 10);
    m_label = makeLabel({}, QStringLiteral("toastLabel"));
    m_label->setTextFormat(Qt::PlainText);
    layout->addWidget(m_label);

    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, [this] {
        if (underMouse())
            m_timer->start(1000);
        else
            hide();
    });
}

void ToastNotification::showMessage(const QString &message, bool success)
{
    m_label->setText(message);
    setProperty("success", success);
    style()->unpolish(this);
    style()->polish(this);
    adjustSize();
    if (parentWidget()) {
        const int x = (parentWidget()->width() - width()) / 2;
        move(qMax(16, x), 18);
    }
    show();
    raise();
    m_timer->start(2400);
}

namespace {

class CopyableTable : public QTableWidget
{
public:
    CopyableTable()
    {
        auto *copy = new QShortcut(QKeySequence::Copy, this);
        copy->setContext(Qt::WidgetWithChildrenShortcut);
        connect(copy, &QShortcut::activated, this, [this] { copyRows(); });

        auto *header = horizontalHeader();
        connect(header, &QHeaderView::sectionResized, this, [this](int, int, int) {
            if (!m_programmaticResize && isVisible()) {
                m_userResized = true;
            }
        });
        connect(header, &QHeaderView::sectionCountChanged, this, [this](int, int) {
            m_userResized = false;
            scheduleColumnUpdate();
        });
        connect(model(), &QAbstractItemModel::rowsInserted, this, [this] { scheduleColumnUpdate(); });
        connect(model(), &QAbstractItemModel::rowsRemoved, this, [this] { scheduleColumnUpdate(); });
        connect(model(), &QAbstractItemModel::modelReset, this, [this] { scheduleColumnUpdate(); });
        connect(model(), &QAbstractItemModel::dataChanged, this, [this] { scheduleColumnUpdate(); });
        connect(model(), &QAbstractItemModel::layoutChanged, this, [this] { scheduleColumnUpdate(); });
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QTableWidget::paintEvent(event);
        if (rowCount() || viewport()->height() < 70) return;
        QPainter painter(viewport());
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(viewport()->rect().center());
        painter.setPen(QPen(QColor("#6682AB"), 1.6));
        for (int x : {-16, -7, 2}) painter.drawRoundedRect(x, -26, 6, 22, 2, 2);
        painter.drawLine(-21, -1, 20, -1);
        painter.setPen(QColor("#566882"));
        painter.drawText(QRect(-100, 7, 200, 26), Qt::AlignCenter, QStringLiteral("暂无记录"));
    }

    void showEvent(QShowEvent *event) override
    {
        QTableWidget::showEvent(event);
        if (!m_userResized) {
            scheduleColumnUpdate();
        }
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QTableWidget::resizeEvent(event);
        if (!m_userResized && event->size().width() != event->oldSize().width()) {
            updateColumnWidths();
        }
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        const auto index = event->reason() == QContextMenuEvent::Keyboard
            ? currentIndex() : indexAt(event->pos());
        if (!index.isValid() && !m_userResized) return;

        QMenu menu(this);
        QAction *copyCell = nullptr;
        QAction *copyRow = nullptr;
        if (index.isValid()) {
            copyCell = menu.addAction(QStringLiteral("复制单元格"));
            copyRow = menu.addAction(QStringLiteral("复制整行"));
        }
        QAction *resetWidths = nullptr;
        if (m_userResized) {
            if (index.isValid()) menu.addSeparator();
            resetWidths = menu.addAction(QStringLiteral("重置自适应列宽"));
        }
        const auto *action = menu.exec(event->globalPos());
        if (!action) return;
        if (action == copyCell)
            QApplication::clipboard()->setText(index.data().toString());
        else if (action == copyRow)
            QApplication::clipboard()->setText(rowText(index.row()));
        else if (action == resetWidths) {
            m_userResized = false;
            updateColumnWidths();
        }
    }

private:
    enum class ColumnRole {
        Compact,
        Medium,
        Primary
    };

    void scheduleColumnUpdate()
    {
        if (m_userResized || m_updatePending) return;
        m_updatePending = true;
        QTimer::singleShot(0, this, [this] {
            m_updatePending = false;
            if (!m_userResized) {
                updateColumnWidths();
            }
        });
    }

    static bool isCompactHeader(const QString &header)
    {
        static const QStringList compactHeaders = {
            QStringLiteral("可借"), QStringLiteral("可借数量"), QStringLiteral("借阅中"),
            QStringLiteral("逾期"), QStringLiteral("有效预约"), QStringLiteral("已续借次数"),
            QStringLiteral("排队号"), QStringLiteral("图书数"), QStringLiteral("逾期天数"),
            QStringLiteral("当前值"), QStringLiteral("状态"), QStringLiteral("图书状态"),
            QStringLiteral("馆藏状态"), QStringLiteral("档案状态"), QStringLiteral("借出日期"),
            QStringLiteral("应还日期"), QStringLiteral("归还日期"), QStringLiteral("入藏日期"),
            QStringLiteral("申请时间"), QStringLiteral("取书截止时间"), QStringLiteral("时间"),
            QStringLiteral("ISBN"), QStringLiteral("条码"), QStringLiteral("副本条码"),
            QStringLiteral("册编号"), QStringLiteral("册号"), QStringLiteral("读者编号"),
            QStringLiteral("读者证号")
        };
        return compactHeaders.contains(header);
    }

    static bool isPrimaryHeader(const QString &header)
    {
        static const QStringList primaryHeaders = {
            QStringLiteral("书名"), QStringLiteral("所属图书"), QStringLiteral("图书"),
            QStringLiteral("详情"), QStringLiteral("续借提示"), QStringLiteral("说明"),
            QStringLiteral("参数")
        };
        return primaryHeaders.contains(header);
    }

    void updateColumnWidths()
    {
        const int cols = columnCount();
        if (cols <= 0) return;
        const int availableW = viewport()->width();
        if (availableW <= 0) return;

        bool hasTitleHeader = false;
        for (int c = 0; c < cols; ++c) {
            const auto *item = horizontalHeaderItem(c);
            if (item && item->text().trimmed() == QStringLiteral("书名")) {
                hasTitleHeader = true;
                break;
            }
        }

        const QFontMetrics headerFm(horizontalHeader()->font());
        const QFontMetrics cellFm(font());
        const QFontMetrics badgeFm(makeBadgeFont(font()));
        const int sampleRows = qMin(rowCount(), 80);

        QVector<int> minW(cols);
        QVector<int> naturalW(cols);
        QVector<int> weight(cols);

        for (int c = 0; c < cols; ++c) {
            const QString headerText = horizontalHeaderItem(c)
                ? horizontalHeaderItem(c)->text().trimmed()
                : QString();
            const int headerW = headerFm.horizontalAdvance(headerText) + 28;

            int maxCellW = 0;
            bool seenText = false;
            bool allNumeric = true;

            for (int r = 0; r < sampleRows; ++r) {
                const auto *cell = item(r, c);
                if (!cell) continue;
                const QString text = cell->text().trimmed();
                if (text.isEmpty()) continue;

                seenText = true;
                if (text.size() > 6) {
                    allNumeric = false;
                } else {
                    bool ok = false;
                    text.toLongLong(&ok);
                    if (!ok) allNumeric = false;
                }

                QColor bg;
                QColor fg;
                const int w = resolveBadgeColors(text, &bg, &fg)
                    ? (badgeFm.horizontalAdvance(text) + 36)
                    : (cellFm.horizontalAdvance(text) + 22);
                maxCellW = qMax(maxCellW, w);
            }

            ColumnRole role = ColumnRole::Medium;
            if (headerText == QStringLiteral("馆藏")) {
                role = (hasTitleHeader || (seenText && allNumeric))
                    ? ColumnRole::Compact
                    : ColumnRole::Primary;
            } else if (isCompactHeader(headerText)) {
                role = ColumnRole::Compact;
            } else if (isPrimaryHeader(headerText)) {
                role = ColumnRole::Primary;
            }

            int capW = 240;
            if (role == ColumnRole::Compact) {
                minW[c] = qMax(60, headerW);
                if (headerText.endsWith(QStringLiteral("日期")))
                    minW[c] = qMax(minW[c], cellFm.horizontalAdvance(QStringLiteral("2026-12-31")) + 28);
                capW = 200;
                weight[c] = 0;
            } else if (role == ColumnRole::Primary) {
                minW[c] = qMax(120, headerW);
                capW = 340;
                weight[c] = 3;
            } else {
                minW[c] = qMax(76, headerW);
                capW = 240;
                weight[c] = 1;
            }

            naturalW[c] = qBound(minW[c], qMax(headerW, maxCellW), capW);
        }

        int totalNatural = 0;
        int totalWeight = 0;
        for (int c = 0; c < cols; ++c) {
            totalNatural += naturalW[c];
            totalWeight += weight[c];
        }

        QVector<int> targetW = naturalW;
        if (totalNatural <= availableW) {
            const int extra = availableW - totalNatural;
            const int effectiveWeight = totalWeight > 0 ? totalWeight : cols;
            int assigned = 0;
            int bestCol = cols - 1;
            int bestWeight = -1;
            for (int c = 0; c < cols; ++c) {
                const int w = totalWeight > 0 ? weight[c] : 1;
                if (w > bestWeight) {
                    bestWeight = w;
                    bestCol = c;
                }
                const int add = extra * w / effectiveWeight;
                targetW[c] += add;
                assigned += add;
            }
            targetW[bestCol] += (extra - assigned);
        } else {
            int deficit = totalNatural - availableW;
            auto shrinkPass = [&](bool flexibleOnly) {
                int roomSum = 0;
                for (int c = 0; c < cols; ++c) {
                    if (flexibleOnly && weight[c] == 0) continue;
                    roomSum += qMax(0, targetW[c] - minW[c]);
                }
                if (roomSum <= 0 || deficit <= 0) return;

                const int toShrink = qMin(deficit, roomSum);
                int shrunk = 0;
                int lastFlex = -1;
                for (int c = 0; c < cols; ++c) {
                    if (flexibleOnly && weight[c] == 0) continue;
                    const int room = qMax(0, targetW[c] - minW[c]);
                    if (room <= 0) continue;
                    lastFlex = c;
                    const int cut = qMin(room, toShrink * room / roomSum);
                    targetW[c] -= cut;
                    shrunk += cut;
                }
                int rem = toShrink - shrunk;
                if (rem > 0 && lastFlex >= 0) {
                    for (int c = 0; c < cols && rem > 0; ++c) {
                        if (flexibleOnly && weight[c] == 0) continue;
                        const int room = qMax(0, targetW[c] - minW[c]);
                        const int take = qMin(room, rem);
                        targetW[c] -= take;
                        shrunk += take;
                        rem -= take;
                    }
                }
                deficit -= shrunk;
            };
            shrinkPass(true);
            if (deficit > 0) {
                shrinkPass(false);
            }
        }

        m_programmaticResize = true;
        auto *header = horizontalHeader();
        for (int c = 0; c < cols; ++c) {
            if (header->sectionSize(c) != targetW[c]) {
                header->resizeSection(c, targetW[c]);
            }
        }
        m_programmaticResize = false;
    }

    QString rowText(int row) const
    {
        QStringList cells;
        for (int visual = 0; visual < columnCount(); ++visual) {
            const int column = horizontalHeader()->logicalIndex(visual);
            if (!isColumnHidden(column))
                cells.append(model()->index(row, column).data().toString());
        }
        return cells.join(QLatin1Char('\t'));
    }

    void copyRows() const
    {
        QStringList rows;
        for (const auto &index : selectionModel()->selectedRows())
            rows.append(rowText(index.row()));
        if (rows.isEmpty() && currentIndex().isValid())
            rows.append(rowText(currentIndex().row()));
        if (!rows.isEmpty())
            QApplication::clipboard()->setText(rows.join(QLatin1Char('\n')));
    }

    bool m_userResized = false;
    bool m_programmaticResize = false;
    bool m_updatePending = false;
};

class AnimatedNavList : public QListWidget
{
public:
    AnimatedNavList()
    {
        m_anim = new QVariantAnimation(this);
        m_anim->setDuration(220);
        m_anim->setEasingCurve(QEasingCurve::OutCubic);
        connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
            m_indicatorRect = value.toRectF();
            viewport()->update();
        });
        connect(this, &QListWidget::currentItemChanged, this,
                [this](QListWidgetItem *current, QListWidgetItem *previous) {
            if (!current) {
                m_anim->stop();
                m_indicatorRect = QRectF();
                viewport()->update();
                return;
            }
            const QRectF target = QRectF(visualItemRect(current));
            if (!m_indicatorRect.isValid() || !previous || !isVisible()) {
                m_anim->stop();
                m_indicatorRect = target;
                viewport()->update();
                return;
            }
            m_anim->stop();
            m_anim->setStartValue(m_indicatorRect);
            m_anim->setEndValue(target);
            m_anim->start();
        });
        connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
            syncIndicatorRect();
        });
    }

protected:
    void showEvent(QShowEvent *event) override
    {
        QListWidget::showEvent(event);
        syncIndicatorRect();
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QListWidget::resizeEvent(event);
        syncIndicatorRect();
    }

    void paintEvent(QPaintEvent *event) override
    {
        if (m_indicatorRect.isValid()) {
            QPainter painter(viewport());
            painter.setRenderHint(QPainter::Antialiasing, true);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(QStringLiteral("#375886")));
            painter.drawRoundedRect(m_indicatorRect, 8, 8);
        }
        QListWidget::paintEvent(event);
    }

private:
    void syncIndicatorRect()
    {
        auto *item = currentItem();
        if (!item) {
            m_indicatorRect = QRectF();
            return;
        }
        const QRectF target = QRectF(visualItemRect(item));
        if (m_anim->state() == QAbstractAnimation::Running) {
            m_anim->setEndValue(target);
        } else {
            m_indicatorRect = target;
            viewport()->update();
        }
    }

    QVariantAnimation *m_anim = nullptr;
    QRectF m_indicatorRect;
};
} // namespace

DashboardChartWidget::DashboardChartWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(170);
    m_emptyState = makeLabel(QStringLiteral("暂无统计数据"), QStringLiteral("mutedText"));
    m_emptyState->setAlignment(Qt::AlignCenter);
    m_emptyState->setParent(this);
}

void DashboardChartWidget::setBars(const QList<QPair<QString, int>> &bars)
{
    m_bars = bars;
    while (m_values.size() > bars.size()) {
        delete m_values.takeLast();
        delete m_captions.takeLast();
    }
    while (m_values.size() < bars.size()) {
        auto *value = makeLabel({}, QStringLiteral("chartValue"));
        auto *caption = makeLabel({}, QStringLiteral("mutedText"));
        for (auto *label : {value, caption}) {
            label->setParent(this);
            label->setAlignment(Qt::AlignCenter);
            label->show();
        }
        m_values.append(value);
        m_captions.append(caption);
    }
    for (qsizetype i = 0; i < bars.size(); ++i) {
        m_values[i]->setText(QString::number(bars[i].second));
        m_captions[i]->setText(bars[i].first);
    }
    m_emptyState->setVisible(bars.isEmpty());
    positionLabels();
    update();
}

void DashboardChartWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    positionLabels();
}

void DashboardChartWidget::positionLabels()
{
    m_emptyState->setGeometry(rect());
    if (m_bars.isEmpty()) return;
    const int step = height()/m_bars.size();
    for (int i=0; i<m_bars.size(); ++i) {
        int y = step*i + step/2 - 18;
        m_captions[i]->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        m_captions[i]->setGeometry(0,y, width()/2,20);
        m_values[i]->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_values[i]->setGeometry(width()/2,y,width()/2,20);
    }
}

void DashboardChartWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    const QColor colors[] = {QColor("#355784"), QColor("#3B8C89"), QColor("#D89B4C"), QColor("#CD5947")};
    int peak = 1;
    for (const auto &bar : m_bars) peak = qMax(peak,bar.second);
    for (int i=0; i<m_bars.size(); ++i) {
        const int y = m_values[i]->y()+26;
        painter.setBrush(QColor("#EBEFF5"));
        painter.drawRoundedRect(0,y,width(),8,4,4);
        painter.setBrush(colors[i%4]);
        painter.drawRoundedRect(0,y,qRound(width()*double(m_bars[i].second)/peak),8,4,4);
    }
}

PageShell::PageShell(const QString &subtitle)
{
    auto *shellLayout = new QHBoxLayout(this);
    shellLayout->setContentsMargins(0, 0, 0, 0);
    shellLayout->setSpacing(0);

    auto *sidebar = makePanel(QStringLiteral("sidebar"));
    sidebar->setFixedWidth(212);
    auto *sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(16, 30, 16, 20);
    sideLayout->setSpacing(8);
    sideLayout->addWidget(makeLabel(QStringLiteral("图书管理系统"), QStringLiteral("brand")));
    sideLayout->addWidget(makeLabel(subtitle, QStringLiteral("brandSub")));
    sideLayout->addSpacing(12);
    auto *jump = new QLineEdit;
    jump->setObjectName(QStringLiteral("jump"));
    jump->setPlaceholderText(QStringLiteral("查找页面    Ctrl+K"));
    jump->setClearButtonEnabled(true);
    sideLayout->addWidget(jump);
    auto *focusJump = new QShortcut(QKeySequence(QStringLiteral("Ctrl+K")), this);
    connect(focusJump, &QShortcut::activated, jump, [jump] { jump->setFocus(); jump->selectAll(); });
    navigation = new AnimatedNavList;
    navigation->setObjectName(QStringLiteral("navigation"));
    navigation->setFrameShape(QFrame::NoFrame);
    navigation->setIconSize(QSize(20, 20));
    sideLayout->addWidget(navigation, 1);
    // Keep the real navigation and its selection stable while filtering.
    auto *results = new QListWidget;
    results->setObjectName(QStringLiteral("jumpResults"));
    results->setIconSize(navigation->iconSize());
    results->hide();
    sideLayout->addWidget(results, 1);
    auto *noMatch = makeLabel(QStringLiteral("没有匹配的页面"), QStringLiteral("brandSub"));
    noMatch->hide();
    sideLayout->addWidget(noMatch);
    connect(jump, &QLineEdit::textChanged, this, [this,results,noMatch](const QString &text) {
        const QString term = text.trimmed();
        results->clear();
        if (!term.isEmpty()) {
            for (int i=0; i<navigation->count(); ++i) {
                auto *entry = navigation->item(i);
                if (!entry->text().contains(term, Qt::CaseInsensitive)) continue;
                auto *match = new QListWidgetItem(entry->icon(), entry->text(), results);
                match->setSizeHint(entry->sizeHint());
                match->setData(Qt::UserRole, i);
            }
        }
        navigation->setVisible(term.isEmpty());
        results->setVisible(!term.isEmpty());
        noMatch->setVisible(!term.isEmpty() && !results->count());
        if (results->count()) results->setCurrentRow(0);
    });
    auto choose = [this,jump](QListWidgetItem *match) {
        if (!match) return;
        const int row = match->data(Qt::UserRole).toInt();
        jump->clear();
        navigation->setCurrentRow(row);
        navigation->scrollToItem(navigation->item(row));
        navigation->setFocus();
    };
    connect(results, &QListWidget::itemClicked, this, choose);
    connect(jump, &QLineEdit::returnPressed, this, [results,choose] { choose(results->currentItem()); });
    auto *confirm = new QShortcut(QKeySequence(Qt::Key_Return), results);
    confirm->setContext(Qt::WidgetShortcut);
    connect(confirm, &QShortcut::activated, results, [results,choose] { choose(results->currentItem()); });
    connect(navigation, &QListWidget::currentRowChanged, jump, &QLineEdit::clear);
    shellLayout->addWidget(sidebar);

    auto *mainArea = new QWidget;
    auto *mainLayout = new QVBoxLayout(mainArea);
    mainLayout->setContentsMargins(28, 20, 28, 22);
    mainLayout->setSpacing(16);
    auto *topBar = new QWidget;
    topBar->setObjectName(QStringLiteral("topBar"));
    header = new QHBoxLayout(topBar);
    header->setContentsMargins(0, 0, 0, 0);
    auto *title = makeLabel({}, QStringLiteral("pageTitle"));
    identity = makeLabel({}, QStringLiteral("userChip"));
    identity->setTextFormat(Qt::PlainText);
    identity->setWordWrap(true);
    logout = new QPushButton(QStringLiteral("退出登录"));
    logout->setObjectName(QStringLiteral("logoutButton"));
    header->addWidget(title);
    header->addStretch();
    sideLayout->addWidget(identity);
    header->addWidget(logout);
    mainLayout->addWidget(topBar);
    pages = new QStackedWidget;
    mainLayout->addWidget(pages, 1);
    shellLayout->addWidget(mainArea, 1);

    connect(navigation, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);
    connect(navigation, &QListWidget::currentItemChanged, title, [title](QListWidgetItem *item) {
        title->setText(item ? item->text() : QString());
    });
    auto *copyPage = new QShortcut(QKeySequence::Copy, navigation);
    copyPage->setContext(Qt::WidgetShortcut);
    connect(copyPage, &QShortcut::activated, navigation, [this] {
        if (const auto *item = navigation->currentItem())
            QApplication::clipboard()->setText(item->text());
    });
}

namespace {
QIcon renderTintedSvgIcon(const QString &resourcePath)
{
    QFile file(resourcePath);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QByteArray svgTemplate = file.readAll();
    auto renderForColor = [&svgTemplate](const QByteArray &color) {
        QByteArray colored = svgTemplate;
        colored.replace("currentColor", color);
        QSvgRenderer renderer(colored);
        QPixmap pixmap(40, 40);
        pixmap.fill(Qt::transparent);
        pixmap.setDevicePixelRatio(2.0);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        renderer.render(&painter, QRectF(0, 0, 20, 20));
        return pixmap;
    };
    QIcon icon;
    icon.addPixmap(renderForColor("#CAD6EC"), QIcon::Normal);
    icon.addPixmap(renderForColor("#FFFFFF"), QIcon::Selected);
    return icon;
}
} // namespace

void PageShell::addPage(const QString &title, QStyle::StandardPixmap icon, QWidget *content)
{
    auto *item = new QListWidgetItem(style()->standardIcon(icon), title, navigation);
    item->setSizeHint(QSize(0, 46));
    pages->addWidget(makeScrollablePage(content));
}

void PageShell::addPage(const QString &title, const QString &iconPath, QWidget *content)
{
    auto *item = new QListWidgetItem(renderTintedSvgIcon(iconPath), title, navigation);
    item->setSizeHint(QSize(0, 46));
    pages->addWidget(makeScrollablePage(content));
}

QLabel *makeLabel(const QString &text, const QString &objectName)
{
    auto *label = new QLabel(text);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    if (!objectName.isEmpty()) {
        label->setObjectName(objectName);
    }
    return label;
}

QFrame *makePanel(const QString &objectName)
{
    auto *panel = new QFrame;
    panel->setObjectName(objectName);
    return panel;
}

void addFormRow(QFormLayout *form, const QString &text, QWidget *field)
{
    auto *label = makeLabel(text);
    label->setBuddy(field);
    form->addRow(label, field);
}

QScrollArea *makeScrollablePage(QWidget *content)
{
    auto *scroll = new QScrollArea;
    scroll->setObjectName(QStringLiteral("pageScrollArea"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    if (auto *layout = content->layout())
        layout->setSizeConstraint(QLayout::SetMinimumSize);
    scroll->setWidget(content);
    return scroll;
}

QVBoxLayout *addScrollableBody(QVBoxLayout *layout)
{
    auto *body = new QWidget;
    auto *bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(makeScrollablePage(body), 1);
    return bodyLayout;
}

QTableWidget *makeTable(const QStringList &headers)
{
    auto *table = new CopyableTable;
    table->setMinimumHeight(320);
    table->setColumnCount(headers.size());
    table->setHorizontalHeaderLabels(headers);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    table->setWordWrap(false);
    table->setTextElideMode(Qt::ElideRight);
    table->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->verticalHeader()->setVisible(false);
    table->verticalHeader()->setDefaultSectionSize(44);
    table->setShowGrid(false);
    table->setMouseTracking(true);
    table->setItemDelegate(new StatusBadgeDelegate(table));
    auto *header = table->horizontalHeader();
    header->setStretchLastSection(false);
    header->setSectionResizeMode(QHeaderView::Interactive);
    header->setMinimumSectionSize(56);
    header->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    return table;
}

QPushButton *makePrimaryButton(const QString &text)
{
    auto *button = new QPushButton(text);
    button->setProperty("role", QStringLiteral("primary"));
    return button;
}

QWidget *makeMetric(const QString &caption, QLabel **valueLabel,
                    const QString &accentName)
{
    auto *panel = makePanel(QStringLiteral("metric"));
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(18, 16, 18, 16);
    auto *captionLabel = makeLabel(caption, QStringLiteral("metricCaption"));
    auto *value = makeLabel(QStringLiteral("0"), QStringLiteral("metricValue"));
    auto *rule = new QFrame;
    rule->setObjectName(QStringLiteral("metricRule"));
    rule->setProperty("accent", accentName);
    rule->setFixedSize(8,8);
    auto *line = new QHBoxLayout;
    line->addWidget(rule);
    line->addWidget(captionLabel, 1);
    layout->addLayout(line);
    layout->addWidget(value);
    *valueLabel = value;
    return panel;
}

QString shortDate(const QDateTime &dateTime)
{
    return dateTime.isValid()
               ? dateTime.toString(QStringLiteral("yyyy-MM-dd"))
               : QStringLiteral("-");
}

qint64 selectedId(const QTableWidget *table)
{
    const auto *item = table->item(table->currentRow(), 0);
    return item ? item->data(Qt::UserRole).toLongLong() : 0;
}

} // namespace WindowWidgets
