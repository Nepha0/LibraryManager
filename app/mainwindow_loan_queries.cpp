#include "mainwindow.h"
#include "servicewidgets.h"
#include "backendintegration.h"
#include "../common/database.h"
#include "../library-backend-c/src/services/BorrowService.h"
#include "../library-backend-c/src/services/OverdueService.h"
#include "../library-backend-c/src/services/RenewService.h"
#include <QCheckBox>
#include <QDateEdit>
#include <QTabWidget>

using namespace ServiceWidgets;

QWidget *MainWindow::buildLoanQueriesPage()
{
    auto *tabs = new QTabWidget;
    tabs->setObjectName(QStringLiteral("loanQueryTabs"));
    auto *history = new ListPage(QStringLiteral("借阅记录"), {{"读者证号", "reader_no"}, {"读者", "reader_name"},
        {"图书", "title"}, {"副本条码", "barcode"}, {"借出日期", "borrowed_at"}, {"应还日期", "due_at"},
        {"归还日期", "returned_at"}, {"状态", "status_text"}});
    auto *readerNo = history->field(QStringLiteral("读者证号"));
    auto *title = history->field(QStringLiteral("书名"));
    auto *status = history->choice({{"全部状态", ""}, {"在借", "active"}, {"已还", "returned"}, {"逾期在借", "overdue"}});
    auto *dates = new QCheckBox(QStringLiteral("借出日期"));
    auto *dateRow = new QHBoxLayout;
    dateRow->addWidget(dates);
    auto *from = new QDateEdit(QDate::currentDate().addDays(-30));
    auto *to = new QDateEdit(QDate::currentDate());
    for (auto *date : {from, to}) {
        date->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
        date->setCalendarPopup(true);
        date->setEnabled(false);
        dateRow->addWidget(date);
        connect(dates, &QCheckBox::toggled, date, &QDateEdit::setEnabled);
    }
    history->actions->addLayout(dateRow);
    history->bind([=](int page) {
        QVariantMap filter{{"reader_no", readerNo->text()}, {"title", title->text()}, {"status", status->currentData()}};
        if (dates->isChecked()) {
            if (from->date() > to->date()) return lib::Result::fail(lib::ErrorCode::InvalidCondition, QStringLiteral("开始日期不能晚于结束日期"));
            filter.insert("from", from->date().toString(Qt::ISODate));
            filter.insert("to", to->date().toString(Qt::ISODate));
        }
        return lib::BorrowService(Database::connection(), nullptr, {}).listLoans(operatorContext(), filter, page, ListPage::pageSize);
    });
    auto *renew = history->button(history->actions, QStringLiteral("续借所选"));
    renew->setEnabled(false);
    connect(history->table, &QTableWidget::itemSelectionChanged, this, [=] {
        const auto row = history->selected();
        renew->setEnabled(!row.isEmpty() && row.value("returned_at").toString().isEmpty());
    });
    connect(renew, &QPushButton::clicked, this, [=] {
        if (!checkPermission(Permission::ManageCirculation)) return;
        const auto id = history->selected().value("loan_id").toLongLong();
        if (id <= 0) return;
        lib::RenewService service(Database::connection(), BackendIntegration::readerEligibility(m_session));
        finishCirculationAction(service.renew(operatorContext(), id));
        history->load();
    });
    tabs->addTab(history, QStringLiteral("借阅记录"));
    auto *overdue = new ListPage(QStringLiteral("逾期记录"), {{"读者证号", "reader_no"}, {"读者", "reader_name"},
        {"图书", "title"}, {"条码", "barcode"}, {"应还日期", "due_at"}, {"逾期天数", "overdue_days"}, {"状态", "status_text"}});
    auto *mode = overdue->choice({{"仅逾期在借", "current"}, {"全部逾期历史", "all"}});
    overdue->bind([=](int page) {
        return lib::OverdueService(Database::connection()).listOverdue(operatorContext(), {{"mode", mode->currentData()}}, page, ListPage::pageSize);
    });
    connect(mode, qOverload<int>(&QComboBox::currentIndexChanged), this, [=] { overdue->load(1); });
    tabs->addTab(overdue, QStringLiteral("逾期管理"));
    m_loadLoanQueries = [=] { (tabs->currentIndex() == 0 ? history : overdue)->load(); };
    connect(tabs, &QTabWidget::currentChanged, this, [this] { m_loadLoanQueries(); });
    return tabs;
}
