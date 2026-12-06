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
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QStackedWidget>
#include <QSvgRenderer>
#include <QTableWidget>
#include <QTimer>
#include <QVariantAnimation>
#include <QVBoxLayout>

namespace WindowWidgets {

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
    if (text == QStringLiteral("可借") || text == QStringLiteral("在馆") ||
        text == QStringLiteral("在馆可借") || text == QStringLiteral("正常") ||
        text == QStringLiteral("已归还") || text == QStringLiteral("已完成") ||
        text == QStringLiteral("有效")) {
        bg = QColor(QStringLiteral("#DCFCE7"));
        fg = QColor(QStringLiteral("#166534"));
    } else if (text == QStringLiteral("已借出") || text == QStringLiteral("借出") ||
               text == QStringLiteral("借阅中") || text == QStringLiteral("未归还") ||
               text == QStringLiteral("待取") || text == QStringLiteral("待取书") ||
               text == QStringLiteral("预约保留待取") || text == QStringLiteral("排队中") ||
               text == QStringLiteral("维修中")) {
        bg = QColor(QStringLiteral("#E0F2FE"));
        fg = QColor(QStringLiteral("#0369A1"));
    } else if (text == QStringLiteral("逾期") || text == QStringLiteral("已逾期") ||
               text == QStringLiteral("遗失") || text == QStringLiteral("遗失报损") ||
               text == QStringLiteral("停用") || text == QStringLiteral("已取消") ||
               text == QStringLiteral("已过期") || text == QStringLiteral("已失效") ||
               text == QStringLiteral("下架") || text == QStringLiteral("已下架")) {
        bg = QColor(QStringLiteral("#FEE2E2"));
        fg = QColor(QStringLiteral("#991B1B"));
    }

    if (!bg.isValid()) {
        QStyledItemDelegate::paint(painter, option, index);
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    if (option.state & QStyle::State_Selected) {
        painter->fillRect(option.rect, option.palette.highlight());
    }

    const QFontMetrics fm(option.font);
    const int pillW = qMin(option.rect.width() - 12, fm.horizontalAdvance(text) + 22);
    const int pillH = 24;
    const QRect pillRect(option.rect.x() + 6,
                         option.rect.y() + (option.rect.height() - pillH) / 2,
                         pillW, pillH);

    painter->setPen(Qt::NoPen);
    painter->setBrush(bg);
    painter->drawRoundedRect(pillRect, pillH / 2.0, pillH / 2.0);

    painter->setPen(fg);
    QFont font = option.font;
    font.setWeight(QFont::DemiBold);
    font.setPixelSize(12);
    painter->setFont(font);
    painter->drawText(pillRect, Qt::AlignCenter, text);
    painter->restore();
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
constexpr int chartSidePadding = 16;
constexpr int chartBottomPadding = 28;
constexpr int chartTopPadding = 24;

class CopyableTable : public QTableWidget
{
public:
    CopyableTable()
    {
        auto *copy = new QShortcut(QKeySequence::Copy, this);
        copy->setContext(Qt::WidgetWithChildrenShortcut);
        connect(copy, &QShortcut::activated, this, [this] { copyRows(); });
    }

protected:
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        const auto index = event->reason() == QContextMenuEvent::Keyboard
            ? currentIndex() : indexAt(event->pos());
        if (!index.isValid()) return;

        QMenu menu(this);
        auto *copyCell = menu.addAction(QStringLiteral("复制单元格"));
        auto *copyRow = menu.addAction(QStringLiteral("复制整行"));
        const auto *action = menu.exec(event->globalPos());
        if (action == copyCell)
            QApplication::clipboard()->setText(index.data().toString());
        else if (action == copyRow)
            QApplication::clipboard()->setText(rowText(index.row()));
    }

private:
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
            painter.setBrush(QColor(QStringLiteral("#0066CC")));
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
    const int slotWidth = (width() - 2 * chartSidePadding) / m_bars.size();
    const int baseline = height() - chartBottomPadding;
    int maximum = 1;
    for (const auto &bar : m_bars) maximum = qMax(maximum, bar.second);
    for (qsizetype i = 0; i < m_bars.size(); ++i) {
        const int barHeight = qMax(4, int(double(m_bars[i].second) / maximum * (baseline - chartTopPadding)));
        const int x = chartSidePadding + i * slotWidth;
        m_values[i]->setGeometry(x, baseline - barHeight - 20, slotWidth, 18);
        m_captions[i]->setGeometry(x, baseline + 6, slotWidth, 20);
    }
}

void DashboardChartWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    if (m_bars.isEmpty()) return;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    const int baseline = height() - chartBottomPadding;
    for (qsizetype i = 0; i < m_values.size(); ++i) {
        const QRect label = m_values[i]->geometry();
        const int barWidth = qMin(44, qMax(18, label.width() / 2));
        const int barTop = label.top() + 20;
        painter.setBrush(i == 0 ? QColor(QStringLiteral("#0066CC"))
                                : QColor(QStringLiteral("#D2D2D7")));
        painter.drawRoundedRect(QRect(label.x() + (label.width() - barWidth) / 2,
                                       barTop, barWidth, baseline - barTop), 6, 6);
    }
}

PageShell::PageShell(const QString &subtitle)
{
    auto *shellLayout = new QHBoxLayout(this);
    shellLayout->setContentsMargins(0, 0, 0, 0);
    shellLayout->setSpacing(0);

    auto *sidebar = makePanel(QStringLiteral("sidebar"));
    sidebar->setFixedWidth(230);
    auto *sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(20, 24, 20, 20);
    sideLayout->setSpacing(8);
    sideLayout->addWidget(makeLabel(QStringLiteral("LibraryManager"), QStringLiteral("brand")));
    sideLayout->addWidget(makeLabel(subtitle, QStringLiteral("brandSub")));
    sideLayout->addSpacing(24);
    navigation = new AnimatedNavList;
    navigation->setObjectName(QStringLiteral("navigation"));
    navigation->setFrameShape(QFrame::NoFrame);
    navigation->setIconSize(QSize(20, 20));
    sideLayout->addWidget(navigation, 1);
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
    header->addWidget(identity);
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
    icon.addPixmap(renderForColor("#333333"), QIcon::Normal);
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
    table->verticalHeader()->setVisible(false);
    table->verticalHeader()->setDefaultSectionSize(40);
    table->setItemDelegate(new StatusBadgeDelegate(table));
    table->horizontalHeader()->setStretchLastSection(true);
    table->horizontalHeader()->setSectionResizeMode(
        QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(
        headers.size() - 1, QHeaderView::Stretch);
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
    rule->setFixedHeight(3);
    layout->addWidget(captionLabel);
    layout->addWidget(value);
    layout->addWidget(rule);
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
