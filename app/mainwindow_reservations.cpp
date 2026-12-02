#include "mainwindow.h"
#include "servicewidgets.h"
#include "backendintegration.h"
#include "../common/database.h"
#include "../library-backend-a/src/services/CopyService.h"
#include "../library-backend-c/src/services/ReservationService.h"
#include "../library-backend-c/src/services/BorrowService.h"
#include "../library-backend-c/src/services/PersonalService.h"
#include <QDebug>
#include <QInputDialog>

using namespace ServiceWidgets;

QWidget *MainWindow::buildReservationsPage()
{
    auto *page = new ListPage(QStringLiteral("图书预约"), {{"书名", "title"}, {"读者编号", "reader_no"},
        {"读者", "reader_name"}, {"排队号", "queue_no"}, {"状态", "status_text"},
        {"申请时间", "requested_at"}, {"取书截止时间", "pickup_deadline"}});
    page->setObjectName(QStringLiteral("reservationManagement"));
    auto *status = page->choice({{"全部状态", ""}, {"排队中", "waiting"}, {"待取", "ready_to_pick"},
        {"已完成", "finished"}, {"已取消", "cancelled"}, {"已失效", "expired"}});
    auto *bookNumber = page->field(QStringLiteral("按图书编号查看队列"));
    page->bind([=](int current) {
        const auto db = Database::connection();
        lib::CopyService copies(db);
        lib::ReservationService service(db, &copies);
        const QString text = bookNumber->text().trimmed();
        QVariantMap filter{{"status", status->currentData()}};
        if (!text.isEmpty()) {
            bool valid;
            const auto id = text.toLongLong(&valid);
            if (!valid || id <= 0) return lib::Result::fail(lib::ErrorCode::InvalidCondition, QStringLiteral("请输入有效的图书编号"));
            if (status->currentIndex() == 0)
                return service.listReservationQueue(operatorContext(), id, current, ListPage::pageSize);
            filter.insert("book_id", id);
        }
        return service.listReservations(operatorContext(), filter, current, ListPage::pageSize);
    });
    auto *promote = page->button(page->actions, QStringLiteral("处理队首"));
    auto *finish = page->button(page->actions, QStringLiteral("办理取书"), true);
    auto *cancel = page->button(page->actions, QStringLiteral("取消所选预约"));
    for (auto *button : {promote, finish, cancel}) button->setEnabled(false);
    connect(page->table, &QTableWidget::itemSelectionChanged, this, [=] {
        const auto row = page->selected();
        const auto value = row.value("status").toString();
        promote->setEnabled(value == QStringLiteral("waiting") || value == QStringLiteral("ready_to_pick"));
        finish->setEnabled(value == QStringLiteral("ready_to_pick"));
        cancel->setEnabled(value == QStringLiteral("waiting") || value == QStringLiteral("ready_to_pick"));
    });
    connect(promote, &QPushButton::clicked, this, [=] {
        if (!checkPermission(Permission::ManageCirculation)) return;
        const auto row = page->selected();
        if (!confirm(this, QStringLiteral("处理「%1」的队首预约？").arg(row.value("title").toString()))) return;
        const auto db = Database::connection();
        lib::CopyService copies(db);
        lib::ReservationService service(db, &copies);
        const auto result = service.promoteNext(operatorContext(), row.value("book_id").toLongLong());
        finishCirculationAction(result);
        if (!result.ok()) page->load();
    });
    connect(finish, &QPushButton::clicked, this, [=] {
        if (!checkPermission(Permission::ManageCirculation)) return;
        const auto row = page->selected();
        bool accepted = false;
        const auto barcode = QInputDialog::getText(this, QStringLiteral("办理预约取书"),
            QStringLiteral("为 %1 办理《%2》取书，请扫描或输入待取副本条码").arg(row.value("reader_name").toString(), row.value("title").toString()),
            QLineEdit::Normal, {}, &accepted).trimmed();
        if (!accepted || barcode.isEmpty()) return;
        const auto db = Database::connection();
        lib::CopyService copies(db);
        lib::BorrowService borrow(db, &copies, BackendIntegration::readerEligibility(m_session));
        const auto result = borrow.borrow(operatorContext(), row.value("reader_id").toLongLong(), barcode,
            BackendIntegration::loanAudit(m_session, QStringLiteral("RESERVATION_PICKUP"), barcode),
            row.value("reservation_id").toLongLong());
        finishCirculationAction(result);
    });
    connect(cancel, &QPushButton::clicked, this, [=] {
        if (!checkPermission(Permission::ManageCirculation)) return;
        const auto id = page->selected().value("reservation_id").toLongLong();
        if (id <= 0 || !confirm(this, QStringLiteral("取消所选预约？"))) return;
        const auto db = Database::connection();
        lib::CopyService copies(db);
        finishCirculationAction(lib::ReservationService(db, &copies).cancelReservation(operatorContext(), id));
    });
    m_loadReservations = [page] { page->load(); };
    return page;
}

void MainWindow::reserveSelectedBook(qint64 bookId)
{
    if (bookId <= 0) { showStatus(QStringLiteral("请先选择要预约的图书"), false); return; }
    qint64 readerId = 0;
    if (m_session.isReader()) {
        if (!checkPermission(Permission::ViewPersonalCenter)) return;
        const auto overview = lib::PersonalService(Database::connection()).getOwnOverview(operatorContext());
        if (!overview.ok()) { showStatus(overview.message, false); return; }
        readerId = overview.data.value("profile").toMap().value("reader_id").toLongLong();
        if (!confirm(this, QStringLiteral("提交预约并加入排队？"))) return;
    } else {
        if (!checkPermission(Permission::ManageCirculation)) return;
        bool accepted = false;
        const QString readerNo = QInputDialog::getText(this, QStringLiteral("预约图书"),
            QStringLiteral("读者编号"), QLineEdit::Normal, {}, &accepted);
        if (!accepted) return;
        QString error;
        readerId = findReaderId(readerNo, &error);
        if (readerId <= 0) { showStatus(error, false); return; }
    }
    const auto db = Database::connection();
    lib::CopyService copies(db);
    lib::ReservationService service(db, &copies, BackendIntegration::readerEligibility(m_session));
    const auto result = service.reserve(operatorContext(), readerId, bookId);
    if (m_session.isReader()) {
        if (result.ok()) refreshReaderPortal();
        QMessageBox feedback(result.ok() ? QMessageBox::Information : QMessageBox::Warning,
            QStringLiteral("预约图书"), result.message, QMessageBox::Ok, this);
        feedback.setTextFormat(Qt::PlainText);
        feedback.exec();
    } else {
        finishCirculationAction(result);
    }
}

void MainWindow::processExpiredReservations()
{
    const auto op = operatorContext();
    if (!PermissionService::hasPermission(op, Permission::ManageCirculation)) return;
    const auto db = Database::connection();
    lib::CopyService copies(db);
    const auto result = lib::ReservationService(db, &copies).processExpiredPickups(op);
    if (!result.ok()) {
        qWarning().noquote() << result.message;
        return;
    }
    if (result.data.value("changed").toBool()) refreshAll();
}

void MainWindow::refreshReservations()
{
    if (m_loadReservations) m_loadReservations();
}
