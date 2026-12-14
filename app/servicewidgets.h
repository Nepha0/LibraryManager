#pragma once

#include "windowwidgets.h"
#include "../common/contract.h"
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <functional>

namespace ServiceWidgets {
using namespace WindowWidgets;
using Columns = QList<QPair<QString, QString>>;

inline void fill(QTableWidget *table, const QVariantList &records, const Columns &columns)
{
    table->clearContents();
    table->setRowCount(records.size());
    for (int i = 0; i < records.size(); ++i) {
        const auto row = records.at(i).toMap();
        for (int j = 0; j < columns.size(); ++j) {
            auto text = row.value(columns.at(j).second).toString();
            if (columns.at(j).second.endsWith(QStringLiteral("_at")) || columns.at(j).second == QStringLiteral("pickup_deadline")) {
                // DATE 列后端给的是纯 "yyyy-MM-dd"（无时间）；DATETIME 列带 T/空格。
                // 只对后者补 HH:mm，避免 DATE 显示成误导性的 00:00。
                if (text.contains(QLatin1Char('T')) || text.contains(QLatin1Char(' '))) {
                    const auto dateTime = QDateTime::fromString(text, Qt::ISODate);
                    if (dateTime.isValid()) text = dateTime.toString(QStringLiteral("yyyy-MM-dd HH:mm"));
                }
            }
            auto *item = new QTableWidgetItem(text);
            if (j == 0)
                item->setData(Qt::UserRole, row);
            if (columns.at(j).second == QStringLiteral("overdue_days") && text.toInt() > 0)
                item->setForeground(QColor(QStringLiteral("#B43838")));
            table->setItem(i, j, item);
        }
    }
}

class ListPage : public QFrame
{
public:
    static constexpr int pageSize = 20;
    using Query = std::function<lib::Result(int)>;

    ListPage(const QString &title, Columns columns) : m_columns(std::move(columns))
    {
        setObjectName(QStringLiteral("panel"));
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(20, 18, 20, 18);
        layout->addWidget(makeLabel(title, QStringLiteral("panelTitle")));
        filters = new QHBoxLayout;
        actions = new QHBoxLayout;
        layout->setSpacing(12);
        layout->addLayout(filters);
        QStringList headers;
        for (const auto &column : m_columns)
            headers.append(column.first);
        table = makeTable(headers);
        layout->addWidget(table, 1);
        layout->addLayout(actions);
        auto *pager = new QHBoxLayout;
        state = makeLabel({}, QStringLiteral("mutedText"));
        state->setTextFormat(Qt::PlainText);
        state->setWordWrap(true);
        pager->addWidget(state, 1);
        previous = new QPushButton(QStringLiteral("上一页"));
        next = new QPushButton(QStringLiteral("下一页"));
        pager->addWidget(previous);
        pager->addWidget(next);
        layout->addLayout(pager);
        previous->setEnabled(false);
        next->setEnabled(false);
        connect(previous, &QPushButton::clicked, this, [this] { load(page - 1); });
        connect(next, &QPushButton::clicked, this, [this] { load(page + 1); });
    }

    QPushButton *button(QHBoxLayout *row, const QString &text, bool primary = false)
    {
        auto *control = primary ? makePrimaryButton(text) : new QPushButton(text);
        row->addWidget(control);
        return control;
    }

    QLineEdit *field(const QString &placeholder)
    {
        auto *edit = new QLineEdit;
        edit->setPlaceholderText(placeholder);
        filters->addWidget(edit, 1);
        connect(edit, &QLineEdit::returnPressed, this, [this] { load(1); });
        return edit;
    }

    QComboBox *choice(const QList<QPair<QString, QString>> &items)
    {
        auto *combo = new QComboBox;
        for (const auto &item : items)
            combo->addItem(item.first, item.second);
        filters->addWidget(combo);
        return combo;
    }

    void bind(Query query)
    {
        m_query = std::move(query);
        connect(button(filters, QStringLiteral("查询"), true), &QPushButton::clicked,
                this, [this] { load(1); });
        actions->addStretch();
    }

    void load(int target = 0)
    {
        if (!m_query)
            return;
        page = qMax(1, target == 0 ? page : target);
        auto result = m_query(page);
        const int last = qMax(1, (result.total + pageSize - 1) / pageSize);
        if (result.ok() && page > last) {
            page = last;
            result = m_query(page);
        }
        fill(table, result.list, m_columns);
        previous->setEnabled(result.ok() && page > 1);
        next->setEnabled(result.ok() && page * pageSize < result.total);
        if (!result.ok())
            state->setText(result.message);
        else if (result.total == 0)
            state->setText(result.message.isEmpty() ? QStringLiteral("没有符合条件的记录") : result.message);
        else
            state->setText(QStringLiteral("第 %1 页 · 共 %2 条").arg(page).arg(result.total)
                + (result.message.isEmpty() ? QString() : QStringLiteral(" · ") + result.message));
    }

    QVariantMap selected() const
    {
        auto *item = table->item(table->currentRow(), 0);
        return item ? item->data(Qt::UserRole).toMap() : QVariantMap{};
    }

    QHBoxLayout *filters;
    QHBoxLayout *actions;
    QTableWidget *table;

private:
    Columns m_columns;
    Query m_query;
    QLabel *state;
    QPushButton *previous;
    QPushButton *next;
    int page = 1;
};

class Form : public QDialog
{
public:
    Form(QWidget *parent, const QString &title) : QDialog(parent)
    {
        setWindowTitle(title);
        setMinimumWidth(420);
        auto *page = new QVBoxLayout(this);
        page->setContentsMargins(22,22,22,22);
        page->setSpacing(16);
        page->addWidget(makeLabel(title, QStringLiteral("panelTitle")));
        auto *body = addScrollableBody(page);
        auto *panel = makePanel();
        body->addWidget(panel);
        layout = new QFormLayout(panel);
        layout->setContentsMargins(20,20,20,20);
        layout->setVerticalSpacing(14);
        layout->setRowWrapPolicy(QFormLayout::WrapLongRows);
        message = makeLabel({}, QStringLiteral("mutedText"));
        message->setTextFormat(Qt::PlainText);
        message->setWordWrap(true);
        body->addWidget(message);
        body->addStretch();
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Save);
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
        buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("保存"));
        buttons->button(QDialogButtonBox::Save)->setProperty("role","primary");
        page->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            result = save();
            if (result.ok())
                accept();
            else
                message->setText(result.message);
        });
    }

    QLineEdit *text(const QString &label, const QString &value = {})
    {
        auto *input = new QLineEdit(value);
        addFormRow(layout, label, input);
        return input;
    }

    QFormLayout *layout;
    std::function<lib::Result()> save;
    lib::Result result;

private:
    QLabel *message;
};

inline bool confirm(QWidget *parent, const QString &message)
{
    return QMessageBox::question(parent, QStringLiteral("确认操作"), message,
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
}
} // namespace ServiceWidgets
