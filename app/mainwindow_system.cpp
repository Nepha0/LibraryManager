#include "mainwindow.h"
#include "servicewidgets.h"
#include "../library-backend-b/src/auth/userservice.h"
#include "../library-backend-b/src/system/operationlogservice.h"
#include "../library-backend-b/src/system/paramservice.h"
#include <QDateEdit>
#include <QCheckBox>
#include <climits>
#include <QSpinBox>
#include <QTabWidget>

using namespace ServiceWidgets;

QWidget *MainWindow::buildSystemPage()
{
    auto *tabs = new QTabWidget;
    tabs->setObjectName(QStringLiteral("systemManagementTabs"));
    auto *users = new ListPage(QStringLiteral("账号与权限"), {{"账号", "username"}, {"姓名", "display_name"},
        {"角色", "role_text"}, {"状态", "enabled_text"}});
    auto *keyword = users->field(QStringLiteral("账号或姓名"));
    const QList<QPair<QString, QString>> roles{{"管理员", "admin"}, {"馆员", "librarian"}, {"读者", "reader"}};
    auto roleFilters = roles;
    roleFilters.prepend({"全部角色", ""});
    auto *roleFilter = users->choice(roleFilters);
    auto *active = users->choice({{"全部状态", ""}, {"启用", "1"}, {"停用", "0"}});
    users->bind([=](int page) {
        QVariantMap filter{{"keyword", keyword->text()}, {"role", roleFilter->currentData()}};
        if (active->currentIndex() > 0) filter.insert("enabled", active->currentData().toInt() == 1);
        auto result = UserService().listUsers(operatorContext(), filter, page, ListPage::pageSize);
        for (auto &item : result.list) {
            auto row = item.toMap();
            const auto role = row.value("role").toString();
            for (const auto &entry : roles)
                if (entry.second == role) row.insert("role_text", entry.first);
            row.insert("enabled_text", row.value("enabled").toBool() ? QStringLiteral("启用") : QStringLiteral("停用"));
            item = row;
        }
        return result;
    });
    const auto userAction = [=](int action) {
        if (!checkPermission(Permission::ManageUsers)) return;
        const auto id = users->selected().value("user_id").toLongLong();
        const bool create = action == 0;
        QVariantMap row;
        if (!create) {
            if (id <= 0) { showStatus(QStringLiteral("请先选择账号"), false); return; }
            const auto result = UserService().getUser(operatorContext(), id);
            if (!result.ok()) { showStatus(result.message, false); return; }
            row = result.data;
        }
        if (action == 4) {
            const bool enabled = !row.value("enabled").toBool();
            if (!confirm(this, (enabled ? QStringLiteral("启用账号「%1」？") : QStringLiteral("停用账号「%1」？")).arg(row.value("username").toString()))) return;
            const auto result = UserService().setUserStatus(operatorContext(), id, enabled);
            if (result.ok()) users->load();
            showStatus(result.message, result.ok());
            return;
        }
        const QStringList titles{"新增账号", "编辑账号", "分配角色", "重置密码"};
        Form form(this, titles.at(action));
        QLineEdit *username = nullptr, *name = nullptr, *password = nullptr;
        QComboBox *role = nullptr;
        if (create || action == 1) {
            username = form.text(QStringLiteral("账号"), row.value("username").toString());
            name = form.text(QStringLiteral("姓名"), row.value("display_name").toString());
        }
        if (create || action == 2) {
            role = new QComboBox;
            for (const auto &entry : roles) role->addItem(entry.first, entry.second);
            role->setCurrentIndex(create ? 2 : role->findData(row.value("role")));
            addFormRow(form.layout, QStringLiteral("角色"), role);
        }
        if (create || action == 3) {
            password = form.text(create ? QStringLiteral("初始密码") : QStringLiteral("新密码"));
            password->setEchoMode(QLineEdit::Password);
        }
        form.save = [&] {
            UserService service;
            const auto op = operatorContext();
            if (action == 2) return service.assignRole(op, id, role->currentData().toString());
            if (action == 3) return service.resetPassword(op, id, password->text());
            QVariantMap values{{"username", username->text()}, {"display_name", name->text()}};
            if (!create) return service.updateUser(op, id, values);
            values.insert("role", role->currentData());
            values.insert("password", password->text());
            return service.addUser(op, values);
        };
        if (form.exec() == QDialog::Accepted) { users->load(); showStatus(form.result.message, true); }
    };
    const QStringList userActions{"新增账号", "编辑账号", "分配角色", "重置密码", "停用／启用"};
    for (int i = 0; i < userActions.size(); ++i)
        connect(users->button(users->actions, userActions.at(i), i == 0), &QPushButton::clicked, this, [=] { userAction(i); });
    tabs->addTab(users, QStringLiteral("用户与权限"));

    auto *parameters = new ListPage(QStringLiteral("流通参数"), {{"参数", "label"}, {"当前值", "value"}});
    const Columns keys{{"借阅期限（天）", "borrow_period_days"}, {"借阅上限（册）", "borrow_limit"},
        {"最大续借次数", "max_renew_times"}, {"预约待取保留期限（天）", "reservation_hold_days"}, {"续借期限（天）", "renew_period_days"}};
    parameters->bind([this, keys](int) {
        const auto op = operatorContext();
        ParamService service;
        auto result = lib::Result::success();
        for (const auto &key : keys) {
            const auto value = service.getIntParam(op, key.second);
            if (!value.ok()) return value;
            result.list.append(QVariantMap{{"label", key.first}, {"key", key.second}, {"value", value.data.value("value")}});
        }
        result.total = result.list.size();
        return result;
    });
    connect(parameters->button(parameters->actions, QStringLiteral("修改所选参数"), true), &QPushButton::clicked, this, [=] {
        if (!checkPermission(Permission::ManageParams)) return;
        const auto row = parameters->selected();
        if (row.isEmpty()) { showStatus(QStringLiteral("请先选择参数"), false); return; }
        Form form(this, QStringLiteral("修改系统参数"));
        auto *value = new QSpinBox;
        value->setRange(row.value("key").toString() == QStringLiteral("max_renew_times") ? 0 : 1, INT_MAX);
        value->setValue(row.value("value").toInt());
        const auto label = row.value("label").toString();
        addFormRow(form.layout, label, value);
        form.save = [&] {
            if (value->value() == row.value("value").toInt()) return lib::Result::success(QStringLiteral("参数未变化"));
            if (!confirm(&form, QStringLiteral("将「%1」从 %2 改为 %3？").arg(label, row.value("value").toString()).arg(value->value())))
                return lib::Result::fail(lib::ErrorCode::InvalidCondition, QStringLiteral("已取消修改"));
            return ParamService().setParam(operatorContext(), row.value("key").toString(), QString::number(value->value()));
        };
        if (form.exec() == QDialog::Accepted) { parameters->load(); showStatus(form.result.message, true); }
    });
    tabs->addTab(parameters, QStringLiteral("系统参数"));

    auto *logs = new ListPage(QStringLiteral("操作日志"), {{"时间", "created_at"}, {"操作人", "operator_name"},
        {"操作类型", "action_type"}, {"对象", "target_text"}, {"详情", "detail"}});
    auto *actionType = logs->field(QStringLiteral("操作类型，如 LOAN_BORROW"));
    auto *enableDates = new QCheckBox(QStringLiteral("按日期筛选"));
    logs->filters->addWidget(enableDates);
    auto *from = new QDateEdit(QDate::currentDate().addDays(-7));
    auto *to = new QDateEdit(QDate::currentDate());
    for (auto *date : {from, to}) {
        date->setCalendarPopup(true);
        date->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
        date->setEnabled(false);
        logs->filters->addWidget(date);
        connect(enableDates, &QCheckBox::toggled, date, &QDateEdit::setEnabled);
    }
    logs->bind([=](int page) {
        QVariantMap filter{{"action_type", actionType->text().trimmed()}};
        if (enableDates->isChecked()) {
            if (from->date() > to->date()) return lib::Result::fail(lib::ErrorCode::InvalidCondition, QStringLiteral("开始日期不能晚于结束日期"));
            filter.insert("from", from->date().startOfDay());
            filter.insert("to", QDateTime(to->date(), QTime(23, 59, 59)));
        }
        auto result = OperationLogService().listLogs(operatorContext(), filter, page, ListPage::pageSize);
        for (auto &item : result.list) {
            auto row = item.toMap();
            row.insert("target_text", QStringLiteral("%1 %2").arg(row.value("target_type").toString(), row.value("target_id").toString()).trimmed());
            item = row;
        }
        return result;
    });
    tabs->addTab(logs, QStringLiteral("操作日志"));
    m_loadSystemTable = [=] {
        if (tabs->currentIndex() == 0) users->load();
        else if (tabs->currentIndex() == 1) parameters->load();
        else logs->load();
    };
    connect(tabs, &QTabWidget::currentChanged, this, [this] { refreshSystemPage(); });
    return tabs;
}

void MainWindow::refreshSystemPage()
{
    if (m_loadSystemTable) m_loadSystemTable();
}
