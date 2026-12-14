#include "folio.h"
#include "mainwindow.h"
#include "backendintegration.h"
#include "windowwidgets.h"
#include "catalogsearch.h"
#include "servicewidgets.h"
#include "../library-backend-a/src/services/CopyService.h"
#include "../library-backend-c/src/services/ReservationService.h"
#include "../common/database.h"
#include "../library-backend-a/src/services/BookService.h"
#include "../library-backend-a/src/services/SearchService.h"
#include "../library-backend-c/src/services/PersonalService.h"
#include "../library-backend-c/src/services/RecommendService.h"
#include "../library-backend-c/src/services/RenewService.h"

#include <QFormLayout>
#include <QFrame>
#include <QListWidget>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <memory>

using namespace WindowWidgets;

namespace {
QString fieldText(const QVariantMap &record, const QString &key)
{
    const QString text = record.value(key).toString();
    return text.isEmpty() ? QStringLiteral("—") : text;
}

QLabel *plainLabel(const QString &text, const QString &style = {})
{
    auto *label = makeLabel(text, style);
    label->setTextFormat(Qt::PlainText);
    return label;
}

QLabel *emptyState(const QString &text)
{
    auto *label = plainLabel(text, QStringLiteral("mutedText"));
    label->setObjectName(QStringLiteral("emptyRecord"));
    label->setAlignment(Qt::AlignCenter);
    return label;
}

QTableWidget *readerTable(const QStringList &headers)
{
    return makeTable(headers);
}

void fillTable(QTableWidget *table, const QVariantList &rows, const QStringList &fields,
               const QString &idField = {})
{
    table->setRowCount(0);
    table->setRowCount(rows.size());
    for (int row = 0; row < rows.size(); ++row) {
        const auto record = rows.at(row).toMap();
        for (int column = 0; column < fields.size(); ++column) {
            table->setItem(row, column, new QTableWidgetItem(fieldText(record, fields.at(column))));
        }
        if (!idField.isEmpty()) {
            table->item(row, 0)->setData(Qt::UserRole, record.value(idField));
        }
    }
}

QWidget *recordTab(const QVariantList &rows, const QString &emptyText,
                   const QStringList &headers, const QStringList &fields)
{
    if (rows.isEmpty()) {
        return emptyState(emptyText);
    }
    auto *table = readerTable(headers);
    fillTable(table, rows, fields);
    auto *panel = makePanel();
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(20,18,20,18);
    auto *filter = new QLineEdit;
    filter->setPlaceholderText(QStringLiteral("在记录中查找书名或册号"));
    filter->setClearButtonEnabled(true);
    auto *count = makeLabel(QStringLiteral("共 %1 条").arg(rows.size()),QStringLiteral("mutedText"));
    auto *header = new QHBoxLayout;
    header->addWidget(filter,1);
    header->addWidget(count);
    layout->addLayout(header);
    layout->addWidget(table,1);
    QObject::connect(filter,&QLineEdit::textChanged,table,[table,count](const QString &term){
        int matches=0;
        for(int i=0;i<table->rowCount();++i) {
            bool match=false;
            for(int j=0;j<2;++j)
                if(auto *item=table->item(i,j))
                    match |= item->text().contains(term.trimmed(),Qt::CaseInsensitive);
            table->setRowHidden(i,!match);
            if(match) ++matches;
        }
        count->setText(QStringLiteral("共 %1 条").arg(matches));
    });
    return panel;
}

QStringList bookFields()
{
    return {QStringLiteral("title"), QStringLiteral("author"), QStringLiteral("publisher"),
            QStringLiteral("category_name"), QStringLiteral("status_text"),
            QStringLiteral("locations_text")};
}

QTableWidget *bookTable()
{
    return readerTable({QStringLiteral("书名"), QStringLiteral("作者"), QStringLiteral("出版社"),
                        QStringLiteral("分类"), QStringLiteral("状态"), QStringLiteral("馆藏位置")});
}
} // namespace

PageShell *MainWindow::buildReaderPortal(const QVariantMap &overview)
{
    auto *page = new PageShell(QStringLiteral("读者个人中心"));
    const auto profile = overview.value(QStringLiteral("profile")).toMap();
    const qint64 readerId = profile.value(QStringLiteral("reader_id")).toLongLong();

    page->identity->setText(QStringLiteral("%1  ·  读者证号 %2")
        .arg(fieldText(profile, QStringLiteral("name")), fieldText(profile, QStringLiteral("reader_no"))));
    auto *refresh = new QPushButton(QStringLiteral("刷新个人中心"));
    page->header->insertWidget(page->header->count() - 1, refresh);
    connect(refresh, &QPushButton::clicked, this, &MainWindow::refreshReaderPortal);
    connect(page->logout, &QPushButton::clicked, this, &MainWindow::handleLogout);

    auto *profilePage = new QWidget;
    auto *profileLayout = new QVBoxLayout(profilePage);
    profileLayout->setContentsMargins(0, 0, 0, 0);
    profileLayout->setSpacing(16);

    auto *heroCard = new FolioLandscape;
    heroCard->setObjectName(QStringLiteral("readerCard"));
    auto *heroLayout = new QHBoxLayout(heroCard);
    heroLayout->setContentsMargins(24, 22, 24, 22);
    heroLayout->setSpacing(18);

    const QString readerName = fieldText(profile, QStringLiteral("name"));
    auto *avatar = new QLabel(readerName.isEmpty() ? QStringLiteral("读") : readerName.left(1));
    avatar->setFixedSize(56, 56);
    avatar->setAlignment(Qt::AlignCenter);
    avatar->setStyleSheet(QStringLiteral(
        "background: #F7CB99; color: #1C2B49; font-size: 22px; font-weight: 600; border-radius: 28px;"));

    auto *heroInfo = new QVBoxLayout;
    heroInfo->setSpacing(4);
    auto *nameLabel = plainLabel(readerName, QStringLiteral("sectionTitle"));
    auto *subLabel = plainLabel(
        QStringLiteral("读者证号：%1  ·  状态：%2")
            .arg(fieldText(profile, QStringLiteral("reader_no")),
                 fieldText(profile, QStringLiteral("status"))),
        QStringLiteral("mutedText"));
    heroInfo->addWidget(nameLabel);
    heroInfo->addWidget(subLabel);

    heroLayout->addWidget(avatar);
    heroLayout->addLayout(heroInfo, 1);
    profileLayout->addWidget(heroCard);

    const int currentCount = overview.value(QStringLiteral("current_loans")).toList().size();
    const int historyCount = overview.value(QStringLiteral("loan_history")).toList().size();
    const int reserveCount = overview.value(QStringLiteral("reservations")).toList().size();

    auto *metricsRow = new QHBoxLayout;
    metricsRow->setSpacing(12);
    QLabel *currVal = nullptr;
    QLabel *histVal = nullptr;
    QLabel *resVal = nullptr;
    metricsRow->addWidget(makeMetric(QStringLiteral("当前借阅"), &currVal, QStringLiteral("blue")));
    metricsRow->addWidget(makeMetric(QStringLiteral("借阅历史"), &histVal, QStringLiteral("green")));
    metricsRow->addWidget(makeMetric(QStringLiteral("当前预约"), &resVal, QStringLiteral("orange")));
    currVal->setText(QString::number(currentCount));
    histVal->setText(QString::number(historyCount));
    resVal->setText(QString::number(reserveCount));
    profileLayout->addLayout(metricsRow);

    auto *detailPanel = makePanel();
    auto *detailLayout = new QVBoxLayout(detailPanel);
    detailLayout->setContentsMargins(24, 20, 24, 20);
    detailLayout->setSpacing(12);
    detailLayout->addWidget(makeLabel(QStringLiteral("基本资料"), QStringLiteral("panelTitle")));

    auto *form = new QFormLayout;
    form->setContentsMargins(0, 4, 0, 0);
    form->setHorizontalSpacing(28);
    form->setVerticalSpacing(14);
    addFormRow(form, QStringLiteral("姓名"), plainLabel(readerName));
    addFormRow(form, QStringLiteral("读者证号"), plainLabel(fieldText(profile, QStringLiteral("reader_no"))));
    addFormRow(form, QStringLiteral("联系方式"), plainLabel(fieldText(profile, QStringLiteral("phone"))));
    addFormRow(form, QStringLiteral("账号状态"), plainLabel(fieldText(profile, QStringLiteral("status"))));
    detailLayout->addLayout(form);
    profileLayout->addWidget(detailPanel);
    auto *findBook = makePrimaryButton(QStringLiteral("检索馆藏    →"));
    connect(findBook, &QPushButton::clicked, page, [page] {
        page->navigation->setCurrentRow(page->pages->count() - 1);
        if (auto *edit = page->findChild<QLineEdit *>(QStringLiteral("readerSearchKeyword")))
            edit->setFocus();
    });
    auto *links = new QHBoxLayout;
    for (const auto &name : {QStringLiteral("当前借阅"),QStringLiteral("预约记录"),QStringLiteral("图书推荐")}) {
        auto *link = new QPushButton(name);
        connect(link,&QPushButton::clicked,page,[page,name] {
            const auto matches=page->navigation->findItems(name,Qt::MatchExactly);
            if(!matches.isEmpty()) page->navigation->setCurrentItem(matches.first());
        });
        links->addWidget(link);
    }
    links->addWidget(findBook);
    profileLayout->addLayout(links);
    profileLayout->addStretch();
    addFormRow(form, QStringLiteral("登记日期"), plainLabel(fieldText(profile, QStringLiteral("registered_at")).left(10)));
    page->addPage(QStringLiteral("个人资料"), QStringLiteral(":/icons/nav-profile.svg"), profilePage);

    const auto active = overview.value(QStringLiteral("active_loans")).toList();
    auto *loans = makePanel();
    auto *loansLayout = new QVBoxLayout(loans);
    loansLayout->setContentsMargins(20, 18, 20, 18);
    auto *actions = new QHBoxLayout;
    auto *renew = makePrimaryButton(QStringLiteral("申请续借"));
    renew->setObjectName(QStringLiteral("readerRenewButton"));
    renew->setEnabled(false);
    actions->addWidget(renew);
    loansLayout->addLayout(actions);
    auto *table = readerTable({QStringLiteral("书名"), QStringLiteral("册号"), QStringLiteral("借出日期"),
                               QStringLiteral("应还日期"), QStringLiteral("已续借次数"), QStringLiteral("续借提示")});
    table->setObjectName(QStringLiteral("readerActiveLoans"));
    fillTable(table, active, {QStringLiteral("title"), QStringLiteral("barcode"),
                             QStringLiteral("borrowed_at"), QStringLiteral("due_at"),
                             QStringLiteral("renew_count")}, QStringLiteral("loan_id"));
    QList<bool> canRenew;
    lib::RenewService service(Database::connection(), BackendIntegration::readerEligibility(m_session));
    for (int row = 0; row < active.size(); ++row) {
        const auto loanId = table->item(row, 0)->data(Qt::UserRole).toLongLong();
        const auto eligibility = service.checkRenewal(operatorContext(), loanId);
        canRenew.append(eligibility.ok());
        const auto hint = eligibility.ok() ? QStringLiteral("可续借") : eligibility.message;
        auto *status = new QTableWidgetItem(hint);
        status->setToolTip(hint);
        table->setItem(row, 5, status);
        auto *dueDate = table->item(row, 3);
        auto font = dueDate->font();
        font.setBold(true);
        dueDate->setFont(font);
    }
    auto *loanHint = plainLabel(active.isEmpty() ? QStringLiteral("当前没有在借图书")
                                                : QStringLiteral("请选择一条在借记录"), QStringLiteral("mutedText"));
    actions->addWidget(loanHint, 1);
    loanHint->setWordWrap(true);
    connect(table, &QTableWidget::itemSelectionChanged, renew, [table, renew, loanHint, canRenew] {
        const int row = table->currentRow();
        const bool selected = row >= 0 && !table->selectedRanges().isEmpty();
        renew->setEnabled(selected && canRenew.value(row));
        const auto *status = selected ? table->item(row, 5) : nullptr;
        loanHint->setText(status ? status->text() : QStringLiteral("请选择一条在借记录"));
    });
    connect(renew, &QPushButton::clicked, page, [this, table] {
        const auto loanId = selectedId(table);
        if (loanId <= 0 || !checkPermission(Permission::ViewPersonalCenter)) return;
        lib::RenewService renewals(Database::connection(), BackendIntegration::readerEligibility(m_session));
        const auto result = renewals.renew(operatorContext(), loanId);
        refreshReaderPortal();
        if (!result.ok()) {
            QMessageBox::warning(this, QStringLiteral("续借未办理"), result.message);
            return;
        }
        showStatus(QStringLiteral("续借成功，新应还日期为 %1")
            .arg(result.data.value(QStringLiteral("new_due_at")).toString()), true);
    });
    loansLayout->addWidget(table, 1);
    page->addPage(QStringLiteral("当前借阅"), QStringLiteral(":/icons/nav-current-loans.svg"), loans);
    page->addPage(QStringLiteral("借阅历史"), QStringLiteral(":/icons/nav-loan-history.svg"),
                  recordTab(overview.value(QStringLiteral("history")).toList(), QStringLiteral("暂无借阅历史"),
                            {QStringLiteral("书名"), QStringLiteral("册号"), QStringLiteral("借出日期"),
                             QStringLiteral("应还日期"), QStringLiteral("归还日期")},
                            {QStringLiteral("title"), QStringLiteral("barcode"), QStringLiteral("borrowed_at"),
                             QStringLiteral("due_at"), QStringLiteral("returned_at")}));
    auto *reservations = new ServiceWidgets::ListPage(QStringLiteral("我的预约"), {
        {"书名", "title"}, {"排队号", "queue_no"}, {"状态", "status_text"},
        {"申请时间", "requested_at"}, {"取书截止时间", "pickup_deadline"}});
    reservations->filters->addStretch();
    reservations->bind([this](int pageNumber) {
        lib::ReservationService service(Database::connection(), nullptr);
        return service.listReservations(operatorContext(), {}, pageNumber, ServiceWidgets::ListPage::pageSize);
    });
    auto *cancel = reservations->button(reservations->actions, QStringLiteral("取消所选预约"));
    cancel->setEnabled(false);
    connect(reservations->table, &QTableWidget::itemSelectionChanged, reservations, [reservations, cancel] {
        const auto status = reservations->selected().value("status").toString();
        cancel->setEnabled(status == QStringLiteral("waiting") || status == QStringLiteral("ready_to_pick"));
    });
    connect(cancel, &QPushButton::clicked, reservations, [this, reservations] {
        if (!checkPermission(Permission::ViewPersonalCenter)) return;
        const auto id = reservations->selected().value("reservation_id").toLongLong();
        if (id <= 0 || !ServiceWidgets::confirm(this, QStringLiteral("取消所选预约？"))) return;
        const auto db = Database::connection();
        lib::CopyService copies(db);
        lib::ReservationService service(db, &copies);
        const auto result = service.cancelReservation(operatorContext(), id);
        if (result.ok()) reservations->load();
        else QMessageBox::warning(this, QStringLiteral("无法取消预约"), result.message);
        showStatus(result.message, result.ok());
    });
    const int reservationsIndex = page->pages->count();
    page->addPage(QStringLiteral("预约记录"), QStringLiteral(":/icons/nav-reader-reservations.svg"), reservations);
    connect(page->pages, &QStackedWidget::currentChanged, reservations, [reservations, reservationsIndex](int index) {
        if (index == reservationsIndex) reservations->load();
    });
    page->addPage(QStringLiteral("逾期信息"), QStringLiteral(":/icons/nav-overdue.svg"),
                  recordTab(overview.value(QStringLiteral("overdue")).toList(), QStringLiteral("当前没有逾期借阅"),
                            {QStringLiteral("书名"), QStringLiteral("应还日期"), QStringLiteral("逾期天数")},
                            {QStringLiteral("title"), QStringLiteral("due_at"), QStringLiteral("overdue_days")}));

    auto *catalog = makePanel();
    auto *catalogLayout = new QVBoxLayout(catalog);
    catalogLayout->setContentsMargins(20, 18, 20, 18);
    auto *searchControls = new QHBoxLayout;
    auto *keyword = new QLineEdit;
    keyword->setClearButtonEnabled(true);
    keyword->setMinimumHeight(46);
    keyword->setObjectName(QStringLiteral("readerSearchKeyword"));
    keyword->setPlaceholderText(QStringLiteral("输入书名、作者或 ISBN"));
    auto *searchButton = makePrimaryButton(QStringLiteral("检索"));
    searchControls->addWidget(keyword, 1);
    searchControls->addWidget(searchButton);
    auto *advanced = new QPushButton(QStringLiteral("高级检索"));
    searchControls->addWidget(advanced);
    connect(advanced, &QPushButton::clicked, page, [this] {
        if (checkPermission(Permission::ViewBooks))
            openAdvancedCatalog(this, operatorContext(), [this](qint64 id) { showBookDetails(id); });
    });
    auto *reserve = new QPushButton(QStringLiteral("预约所选图书"));
    auto *details = new QPushButton(QStringLiteral("查看详情"));
    auto *catalogActions = new QHBoxLayout;
    catalogActions->addWidget(details);
    catalogActions->addWidget(reserve);
    catalogActions->addStretch();
    catalogLayout->addLayout(searchControls);

    auto *results = bookTable();
    results->setObjectName(QStringLiteral("readerSearchResults"));
    catalogLayout->addWidget(results, 1);
    catalogLayout->addLayout(catalogActions);
    auto *pager = new QHBoxLayout;
    auto *searchStatus = plainLabel(QString(), QStringLiteral("mutedText"));
    auto *previous = new QPushButton(QStringLiteral("上一页"));
    auto *next = new QPushButton(QStringLiteral("下一页"));
    previous->setEnabled(false);
    next->setEnabled(false);
    pager->addWidget(searchStatus, 1);
    pager->addWidget(previous);
    pager->addWidget(next);
    catalogLayout->addLayout(pager);
    struct SearchState { QString keyword; int page = 1; };
    auto searchState = std::make_shared<SearchState>();
    const auto search = [this, results, searchStatus, previous, next, searchState](int targetPage) {
        if (!checkPermission(Permission::ViewBooks)) {
            return;
        }
        constexpr int pageSize = 15;
        lib::SearchService service(Database::connection());
        const auto result = service.search(operatorContext(), searchState->keyword, targetPage, pageSize);
        fillTable(results, result.list, bookFields(), QStringLiteral("book_id"));
        if (!result.ok()) {
            searchStatus->setText(result.message);
            previous->setEnabled(false);
            next->setEnabled(false);
            return;
        }
        searchState->page = targetPage;
        const int pages = (result.total + pageSize - 1) / pageSize;
        previous->setEnabled(targetPage > 1);
        next->setEnabled(targetPage < pages);
        searchStatus->setText(pages > 0 ? QStringLiteral("第 %1 / %2 页，共 %3 本书目。双击查看详情")
                                             .arg(targetPage).arg(pages).arg(result.total)
                                       : QStringLiteral("没有匹配的图书，请更换关键词"));
    };
    const auto startSearch = [search, searchState, keyword] {
        searchState->keyword = keyword->text().trimmed();
        search(1);
    };
    connect(keyword, &QLineEdit::returnPressed, page, startSearch);
    connect(searchButton, &QPushButton::clicked, page, startSearch);
    connect(previous, &QPushButton::clicked, page, [search, searchState] { search(searchState->page - 1); });
    connect(next, &QPushButton::clicked, page, [search, searchState] { search(searchState->page + 1); });

    const auto openBook = [this](QTableWidget *table, int row) {
        const auto *item = table->item(row, 0);
        if (item) showBookDetails(item->data(Qt::UserRole).toLongLong());
    };
    details->setEnabled(false);
    reserve->setEnabled(false);
    connect(results, &QTableWidget::itemSelectionChanged, page, [results, details, reserve] {
        const bool selected = !results->selectedRanges().isEmpty() && selectedId(results) > 0;
        details->setEnabled(selected);
        reserve->setEnabled(selected);
    });
    connect(details, &QPushButton::clicked, page, [openBook, results] { openBook(results, results->currentRow()); });
    connect(reserve, &QPushButton::clicked, page, [this, results] {
        reserveSelectedBook(selectedId(results));
    });
    connect(results, &QTableWidget::cellDoubleClicked, page, [openBook, results](int row, int) { openBook(results, row); });

    auto *recommendations = makePanel();
    auto *recommendLayout = new QVBoxLayout(recommendations);
    recommendLayout->setContentsMargins(20, 18, 20, 18);
    auto *goToSearch = new QPushButton(QStringLiteral("去检索图书"));
    auto *shelfHeader = new QHBoxLayout;
    shelfHeader->addWidget(makeLabel(QStringLiteral("为你选书"),QStringLiteral("panelTitle")));
    shelfHeader->addStretch();
    shelfHeader->addWidget(goToSearch);
    recommendLayout->addLayout(shelfHeader);
    lib::RecommendService recommend(Database::connection());
    const auto recommended = recommend.recommend(operatorContext(), readerId);
    if (recommended.ok() && !recommended.list.isEmpty()) {
        auto *table = bookTable();
        fillTable(table, recommended.list, bookFields(), QStringLiteral("book_id"));
        auto *shelf = new QHBoxLayout;
        for(int i=0; i<qMin(3, table->rowCount()); ++i) {
            const auto title=table->item(i,0)->text();
            auto *tile=new QPushButton;
            tile->setObjectName(QStringLiteral("bookTile"));
            tile->setProperty("odd",i%2!=0);
            tile->setToolTip(title.toHtmlEscaped());
            tile->setText(QStringLiteral("0%1    /    %2\n\n%3").arg(i+1)
                .arg(table->item(i,3)->text().left(9),tile->fontMetrics().elidedText(title,Qt::ElideRight,175)));
            connect(tile,&QPushButton::clicked,page,[openBook,table,i]{openBook(table,i);});
            shelf->addWidget(tile,1);
        }
        recommendLayout->addLayout(shelf);
        recommendLayout->addWidget(table, 1);
        connect(table, &QTableWidget::cellDoubleClicked, page, [openBook, table](int row, int) { openBook(table, row); });
    } else {
        recommendLayout->addWidget(emptyState(recommended.ok() ? QStringLiteral("暂无荐书")
                                                              : QStringLiteral("推荐暂时不可用")), 1);
    }
    page->addPage(QStringLiteral("图书推荐"), QStringLiteral(":/icons/nav-recommend.svg"), recommendations);
    const int catalogIndex = page->pages->count();
    page->addPage(QStringLiteral("图书检索"), QStringLiteral(":/icons/nav-search.svg"), catalog);
    connect(goToSearch, &QPushButton::clicked, page, [page, catalogIndex, keyword] {
        page->navigation->setCurrentRow(catalogIndex);
        keyword->setFocus();
    });
    page->navigation->setCurrentRow(0);
    return page;
}

void MainWindow::refreshReaderPortal()
{
    if (!m_readerPortal || !checkPermission(Permission::ViewPersonalCenter)) {
        return;
    }
    lib::PersonalService service(Database::connection());
    const auto overview = service.getOwnOverview(operatorContext());
    if (!overview.ok()) {
        showStatus(overview.message, false);
        return;
    }
    auto *previous = m_readerPortal;
    const int currentPage = previous->navigation->currentRow();
    m_readerPortal = buildReaderPortal(overview.data);
    m_readerPortal->navigation->setCurrentRow(currentPage);
    m_rootStack->addWidget(m_readerPortal);
    m_rootStack->setCurrentWidget(m_readerPortal);
    m_rootStack->removeWidget(previous);
    previous->deleteLater();
}
