#pragma once

#include <QDateTime>
#include <QList>
#include <QPair>
#include <QStringList>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QWidget>

class QFormLayout;
class QFrame;
class QHBoxLayout;
class QLabel;
class QListWidget;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QTableWidget;
class QVBoxLayout;

namespace WindowWidgets {

class StatusBadgeDelegate : public QStyledItemDelegate
{
public:
    explicit StatusBadgeDelegate(QObject *parent = nullptr);
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option,
                   const QModelIndex &index) const override;
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view,
                   const QStyleOptionViewItem &option,
                   const QModelIndex &index) override;
};

class ToastNotification : public QWidget
{
public:
    explicit ToastNotification(QWidget *parent = nullptr);
    void showMessage(const QString &message, bool success);

private:
    QLabel *m_label = nullptr;
    QTimer *m_timer = nullptr;
};

class DashboardChartWidget : public QWidget
{
public:
    explicit DashboardChartWidget(QWidget *parent = nullptr);
    void setBars(const QList<QPair<QString, int>> &bars);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void positionLabels();
    QList<QPair<QString, int>> m_bars;
    QList<QLabel *> m_values;
    QList<QLabel *> m_captions;
    QLabel *m_emptyState = nullptr;
};

class PageShell : public QWidget
{
public:
    explicit PageShell(const QString &subtitle);
    void addPage(const QString &title, QStyle::StandardPixmap icon, QWidget *content);
    void addPage(const QString &title, const QString &iconPath, QWidget *content);

    QListWidget *navigation;
    QStackedWidget *pages;
    QHBoxLayout *header;
    QLabel *identity;
    QPushButton *logout;
};

QLabel *makeLabel(const QString &text, const QString &objectName = {});
QFrame *makePanel(const QString &objectName = QStringLiteral("panel"));
void addFormRow(QFormLayout *form, const QString &text, QWidget *field);
QScrollArea *makeScrollablePage(QWidget *content);
QVBoxLayout *addScrollableBody(QVBoxLayout *layout);
QTableWidget *makeTable(const QStringList &headers);
QPushButton *makePrimaryButton(const QString &text);
QWidget *makeMetric(const QString &caption, QLabel **valueLabel, const QString &accentName);
QString shortDate(const QDateTime &dateTime);
qint64 selectedId(const QTableWidget *table);

} // namespace WindowWidgets
