#include "service_smoke_test.h"
#include "../app/backendintegration.h"

#include "../books/bookservice.h"
#include "../common/database.h"
#include "../library-backend-a/src/services/BookService.h"
#include "../library-backend-a/src/services/AdvancedSearchService.h"
#include "../library-backend-a/src/services/ImportExportService.h"
#include "../library-backend-c/src/services/OverdueService.h"
#include "../library-backend-b/src/auth/userservice.h"
#include "../library-backend-b/src/system/paramservice.h"
#include <QTemporaryDir>
#include <QFileInfo>
#include "../library-backend-a/src/services/CopyService.h"
#include "../library-backend-c/src/services/BorrowService.h"
#include "../library-backend-c/src/services/PersonalService.h"
#include "../library-backend-c/src/services/RecommendService.h"
#include "../library-backend-c/src/services/RenewService.h"
#include "../library-backend-c/src/services/ReservationService.h"
#include "../library-backend-c/src/services/ReturnService.h"
#include "../statistics/statisticsservice.h"
#include "../library-backend-b/src/readers/readerservice.h"

#include <QDateTime>
#include <QDebug>
#include <QSqlQuery>

bool runServiceSmokeTest()
{
    QString error;
    if (!Database::initializeSmokeTest(&error)) {
        qCritical().noquote() << error;
        return false;
    }

    const lib::Result login = AuthService::login(
        QStringLiteral("admin"), QStringLiteral("admin123"));
    if (!login.ok()) {
        qCritical().noquote() << login.message;
        return false;
    }

    const QString roleName = login.data.value(QStringLiteral("role")).toString();
    const lib::Role role = roleName == QStringLiteral("admin")
        ? lib::Role::Admin
        : (roleName == QStringLiteral("librarian")
               ? lib::Role::Librarian
               : lib::Role::Reader);
    const lib::OperatorContext op{
        login.data.value(QStringLiteral("user_id")).toLongLong(),
        login.data.value(QStringLiteral("user_name")).toString(),
        role,
        login.data.value(QStringLiteral("authenticated")).toBool(),
        login.data.value(QStringLiteral("session_generation")).toLongLong()};
    UserSession session = UserSession::fromOperatorContext(op);
    session.displayName = login.data.value(QStringLiteral("display_name"))
                              .toString();

    const QString suffix = QString::number(QDateTime::currentMSecsSinceEpoch());
    const QString readerNo = QStringLiteral("SMOKE-%1").arg(suffix);
    const QString readerName = QStringLiteral("冒烟测试读者");
    ReaderService readers;
    QVariantMap readerFields{
        {QStringLiteral("reader_no"), readerNo},
        {QStringLiteral("name"), readerName},
        {QStringLiteral("phone"), QString()}};
    if (!readers.addReader(op, readerFields).ok()) {
        qCritical().noquote() << "Could not create smoke reader.";
        return false;
    }
    const QString nextReaderNo = readerNo + QStringLiteral("-NEXT");
    readerFields.insert(QStringLiteral("reader_no"), nextReaderNo);
    if (!readers.addReader(op, readerFields).ok()) {
        qCritical().noquote() << "Could not create second smoke reader.";
        return false;
    }
    int readerId = 0;
    int nextReaderId = 0;
    QVariantMap readerFilter;
    readerFilter.insert(QStringLiteral("reader_no"), readerNo);
    const lib::Result readerPage = readers.listReaders(
        op, readerFilter, 1, 20);
    for (const QVariant &value : readerPage.list) {
        const QVariantMap reader = value.toMap();
        if (reader.value(QStringLiteral("reader_no")).toString() == readerNo) {
            readerId = reader.value(QStringLiteral("reader_id")).toInt();
        }
    }
    readerFilter.insert(QStringLiteral("reader_no"), nextReaderNo);
    const lib::Result nextReaderPage = readers.listReaders(
        op, readerFilter, 1, 20);
    for (const QVariant &value : nextReaderPage.list) {
        const QVariantMap reader = value.toMap();
        if (reader.value(QStringLiteral("reader_no")).toString() == nextReaderNo) {
            nextReaderId = reader.value(QStringLiteral("reader_id")).toInt();
        }
    }
    if (!readerPage.ok() || !nextReaderPage.ok()
        || readerId == 0 || nextReaderId == 0) {
        qCritical().noquote() << "Smoke test could not find its readers."
                              << readerPage.message << nextReaderPage.message;
        return false;
    }

    StatisticsService statistics;
    const DashboardStats before = statistics.dashboard(session, &error);
    if (!error.isEmpty()) {
        qCritical().noquote() << error;
        return false;
    }

    BookService books;
    const QString isbn =
        QStringLiteral("SMOKE-%1").arg(suffix);
    const QString title = QStringLiteral("冒烟测试图书");
    if (!books.addBook(session, title,
                       QStringLiteral("测试作者"), isbn,
                       QStringLiteral("计算机"), 1, &error)) {
        qCritical().noquote() << error;
        return false;
    }

    const auto db = Database::connection();
    lib::BookService catalog(db);
    const auto found = catalog.listBooks(op, {{QStringLiteral("keyword"), suffix.right(10)}});
    if (!found.ok() || found.list.size() != 1) {
        qCritical().noquote() << "Smoke test could not search the new book." << found.message;
        return false;
    }
    const qint64 bookId = found.list.front().toMap().value(QStringLiteral("book_id")).toLongLong();
    lib::CopyService copies(db);
    const auto bookCopies = copies.listCopiesByBook(op, bookId);
    if (!bookCopies.ok() || bookCopies.list.size() != 1) {
        qCritical().noquote() << "Smoke test could not find the new copy." << bookCopies.message;
        return false;
    }
    const QString barcode = bookCopies.list.front().toMap().value(QStringLiteral("barcode")).toString();
    const auto eligibility = BackendIntegration::readerEligibility(session);
    lib::BorrowService borrowing(db, &copies, eligibility);
    const auto borrowAudit = BackendIntegration::loanAudit(session, QStringLiteral("LOAN_BORROW"), barcode);
    const auto loan = borrowing.borrow(op, readerId, barcode, borrowAudit);
    if (!loan.ok()) {
        qCritical().noquote() << "Borrow failed:" << loan.message;
        return false;
    }
    const qint64 loanId = loan.data.value(QStringLiteral("loan_id")).toLongLong();
    const DashboardStats during = statistics.dashboard(session, &error);
    if (!error.isEmpty() || during.activeLoans != before.activeLoans + 1
        || during.availableCopies != before.availableCopies) {
        qCritical().noquote() << "Borrow did not update statistics as expected." << error;
        return false;
    }
    const auto duplicate = borrowing.borrow(op, nextReaderId, barcode);
    if (duplicate.code != lib::toErrorCode(lib::ErrorCodeC::CopyNotAvailable)) {
        qCritical().noquote() << "A second borrow was not rejected as expected." << duplicate.message;
        return false;
    }
    lib::RenewService renewals(db, eligibility);
    const auto renewed = renewals.renew(op, loanId);
    const QString dueAt = loan.data.value(QStringLiteral("due_at")).toString();
    if (!renewed.ok() || renewed.data.value(QStringLiteral("new_due_at")).toString() <= dueAt) {
        qCritical().noquote() << "Renew failed:" << renewed.message;
        return false;
    }
    lib::ReservationService reservations(db, &copies, eligibility);
    const auto reserved = reservations.reserve(op, nextReaderId, bookId);
    const qint64 reservationId = reserved.data.value(QStringLiteral("reservation_id")).toLongLong();
    if (!reserved.ok() || reservationId <= 0) {
        qCritical().noquote() << "Reserve failed:" << reserved.message;
        return false;
    }
    lib::ReturnService returns(db, &copies);
    const auto returnAudit = BackendIntegration::loanAudit(session, QStringLiteral("LOAN_RETURN"), barcode);
    const auto returned = returns.returnBook(op, {{QStringLiteral("loan_id"), loanId}}, returnAudit);
    if (!returned.ok()) {
        qCritical().noquote() << "Return failed:" << returned.message;
        return false;
    }
    const auto queue = reservations.listReservations(op, {{QStringLiteral("book_id"), bookId}});
    if (!queue.ok() || queue.list.size() != 1 ||
        queue.list.front().toMap().value(QStringLiteral("status")) != QStringLiteral("ready_to_pick")) {
        qCritical().noquote() << "Return did not make the reservation ready." << queue.message;
        return false;
    }
    const auto cancelled = reservations.cancelReservation(op, reservationId);
    if (!cancelled.ok()) {
        qCritical().noquote() << "Cancel failed:" << cancelled.message;
        return false;
    }

    const auto history = statistics.loanHistory(session, 1, &error);
    if (history.isEmpty() || history.front().readerNo != readerNo
        || !history.front().returnedAt.isValid()) {
        qCritical().noquote() << "Returned loan is missing from history." << error;
        return false;
    }
    const DashboardStats stats = statistics.dashboard(session, &error);
    if (!error.isEmpty() || stats.titles != before.titles + 1
        || stats.availableCopies != before.availableCopies + 1
        || stats.activeLoans != before.activeLoans) {
        qCritical().noquote()
            << (error.isEmpty() ? QStringLiteral("统计数据异常") : error);
        return false;
    }
    const auto readerLogin = AuthService::login(QStringLiteral("reader"), QStringLiteral("reader123"));
    if (!readerLogin.ok()) {
        qCritical().noquote() << "Demo reader login failed:" << readerLogin.message;
        return false;
    }
    const lib::OperatorContext readerOp{
        readerLogin.data.value(QStringLiteral("user_id")).toLongLong(),
        readerLogin.data.value(QStringLiteral("user_name")).toString(),
        lib::Role::Reader,
        readerLogin.data.value(QStringLiteral("authenticated")).toBool(),
        readerLogin.data.value(QStringLiteral("session_generation")).toLongLong()};
    lib::PersonalService personal(db);
    const auto overview = personal.getOwnOverview(readerOp);
    const auto profile = overview.data.value(QStringLiteral("profile")).toMap();
    const qint64 demoReaderId = profile.value(QStringLiteral("reader_id")).toLongLong();
    if (!overview.ok() || profile.value(QStringLiteral("reader_no")).toString() != QStringLiteral("R001")
        || personal.getPersonalOverview(readerOp, readerId).code != lib::ErrorCode::NoPermission) {
        qCritical().noquote() << "Reader portal profile or access check failed:" << overview.message;
        return false;
    }
    lib::RecommendService recommendations(db);
    const auto recommended = recommendations.recommend(readerOp, demoReaderId);
    if (!recommended.ok() || recommended.list.isEmpty()
        || recommendations.recommend(readerOp, readerId).code != lib::ErrorCode::NoPermission) {
        qCritical().noquote() << "Reader recommendations or access check failed:" << recommended.message;
        return false;
    }
    lib::RenewService readerRenewals(db, BackendIntegration::readerEligibility(UserSession::fromOperatorContext(readerOp)));
    if (readerRenewals.checkRenewal(readerOp, loanId).code != lib::ErrorCode::NoPermission) {
        qCritical() << "Reader renewal exposed somebody else's loan.";
        return false;
    }
    const auto ownLoan = borrowing.borrow(op, demoReaderId, barcode);
    if (!ownLoan.ok()) {
        qCritical().noquote() << "Demo reader loan fixture failed:" << ownLoan.message;
        return false;
    }
    const auto ownLoanId = ownLoan.data.value(QStringLiteral("loan_id")).toLongLong();
    const auto preflight = readerRenewals.checkRenewal(readerOp, ownLoanId);
    const auto ownRenewed = readerRenewals.renew(readerOp, ownLoanId);
    const auto ownReturned = returns.returnBook(op, {{QStringLiteral("loan_id"), ownLoanId}});
    if (!preflight.ok() || !ownRenewed.ok() || !ownReturned.ok()
        || ownRenewed.data.value(QStringLiteral("renew_count")).toInt() != 1
        || ownRenewed.data.value(QStringLiteral("new_due_at")).toString()
           <= ownLoan.data.value(QStringLiteral("due_at")).toString()) {
        qCritical().noquote() << "Reader renewal flow failed:" << preflight.message << ownRenewed.message << ownReturned.message;
        return false;
    }
    const auto username = QStringLiteral("smoke_reader_%1").arg(suffix);
    const auto password = QStringLiteral("smokeReader123");
    const auto createdAccount = UserService().addUser(op,
        {{"username", username}, {"display_name", readerName}, {"password", password}, {"role", "reader"}});
    const auto forbiddenBind = readers.linkReaderAccount(readerOp, readerId, username);
    const auto linked = readers.linkReaderAccount(op, readerId, username);
    const auto duplicateBind = readers.linkReaderAccount(op, nextReaderId, username);
    const auto linkedAccount = AuthService::login(username, password);
    const auto linkedReader = lib::PersonalService(db).getOwnOverview({linkedAccount.data.value("user_id").toLongLong(),
        username, lib::Role::Reader, linkedAccount.ok(), linkedAccount.data.value("session_generation").toLongLong()});
    if (!createdAccount.ok() || forbiddenBind.code != lib::ErrorCode::NoPermission || !linked.ok()
        || duplicateBind.code != lib::toErrorCode(lib::ErrorCodeB::ReaderAccountAlreadyLinked)
        || !linkedReader.ok() || linkedReader.data.value("profile").toMap().value("reader_id").toInt() != readerId) {
        qCritical().noquote() << "Reader account binding failed:" << createdAccount.message << forbiddenBind.message
            << linked.message << duplicateBind.message << linkedAccount.message << linkedReader.message;
        return false;
    }
    const auto reserveLoan = borrowing.borrow(op, readerId, barcode);
    const auto selfReservation = reservations.reserve(readerOp, demoReaderId, bookId);
    const auto selfReservationId = selfReservation.data.value("reservation_id").toLongLong();
    const auto ready = returns.returnBook(op, {{"loan_id", reserveLoan.data.value("loan_id")}});
    const auto privateQueue = reservations.listReservations(readerOp, {{"book_id", bookId}});
    const auto refused = reservations.cancelReservation(readerOp, reservationId);
    const auto selfCancelled = reservations.cancelReservation(readerOp, selfReservationId);
    const auto released = copies.getCopyByBarcode(op, barcode);
    if (!reserveLoan.ok() || !selfReservation.ok() || !ready.ok() || !privateQueue.ok() || privateQueue.total != 1
        || refused.code != lib::ErrorCode::NoPermission || !selfCancelled.ok()
        || released.data.value("status").toString() != QStringLiteral("available")) {
        qCritical().noquote() << "Reader appointment cancellation and inventory release failed:"
            << reserveLoan.message << selfReservation.message << ready.message << privateQueue.message
            << refused.message << selfCancelled.message;
        return false;
    }
    const auto checkout = borrowing.borrow(op, readerId, barcode);
    const auto pickupRequest = reservations.reserve(readerOp, demoReaderId, bookId);
    const auto pickupId = pickupRequest.data.value("reservation_id").toLongLong();
    const auto returnedForPickup = returns.returnBook(op, {{"loan_id", checkout.data.value("loan_id")}});
    const auto wrongSelection = borrowing.borrow(op, demoReaderId, barcode, {}, pickupId + 1);
    const auto wrongBarcode = borrowing.borrow(op, demoReaderId, QStringLiteral("DEMO-CATALOG-001-C01"), {}, pickupId);
    const auto pickup = borrowing.borrow(op, demoReaderId, barcode, {}, pickupId);
    const auto completed = reservations.listReservations(readerOp, {{"book_id", bookId}, {"status", "finished"}});
    const auto returnPickup = returns.returnBook(op, {{"loan_id", pickup.data.value("loan_id")}});
    if (!checkout.ok() || !pickupRequest.ok() || !returnedForPickup.ok() || wrongSelection.ok() || wrongBarcode.ok() || !pickup.ok()
        || !completed.ok() || completed.total != 1 || !returnPickup.ok()) {
        qCritical().noquote() << "Reservation pickup failed:" << checkout.message << pickupRequest.message
            << returnedForPickup.message << wrongSelection.message << pickup.message << completed.message;
        return false;
    }
    const auto expiryLoan = borrowing.borrow(op, readerId, barcode);
    const auto firstInQueue = reservations.reserve(readerOp, demoReaderId, bookId);
    const auto secondInQueue = reservations.reserve(op, nextReaderId, bookId);
    const auto returnForExpiry = returns.returnBook(op, {{"loan_id", expiryLoan.data.value("loan_id")}});
    QSqlQuery expire(db);
    expire.prepare(QStringLiteral("UPDATE reservations SET pickup_deadline = ? WHERE id = ? AND status = 'ready_to_pick'"));
    expire.addBindValue(QDateTime::currentDateTime().addDays(-1));
    expire.addBindValue(firstInQueue.data.value("reservation_id"));
    const bool setExpired = expire.exec() && expire.numRowsAffected() == 1;
    expire.finish();
    const auto swept = reservations.processExpiredPickups(op);
    const auto expired = reservations.listReservations(op, {{"book_id", bookId}, {"status", "expired"}});
    const auto promoted = reservations.listReservations(op, {{"book_id", bookId}, {"status", "ready_to_pick"}});
    if (!expiryLoan.ok() || !firstInQueue.ok() || !secondInQueue.ok() || !returnForExpiry.ok() || !setExpired
        || !swept.ok() || !expired.ok() || expired.total != 1 || !promoted.ok() || promoted.total != 1
        || promoted.list.front().toMap().value("reservation_id") != secondInQueue.data.value("reservation_id")) {
        qCritical().noquote() << "Expired reservation did not release its copy and promote the next reader:"
            << expiryLoan.message << firstInQueue.message << secondInQueue.message << swept.message;
        return false;
    }
    if (!reservations.cancelReservation(op, secondInQueue.data.value("reservation_id").toLongLong()).ok()) {
        qCritical() << "Could not release the follow-up reservation.";
        return false;
    }
    const auto catalogSearch = lib::AdvancedSearchService(db).advancedSearch(op,
        {{"isbn", isbn}, {"yearFrom", 2000}}, QStringLiteral("title"), true);
    const auto catalogAvailable = lib::AdvancedSearchService(db).advancedSearch(readerOp,
        {{"isbn", isbn}, {"copyStatus", "AVAILABLE"}});
    if (!catalogSearch.ok() || !catalogAvailable.ok() || catalogAvailable.total != 1) {
        qCritical().noquote() << "Advanced catalog query failed:" << catalogSearch.message << catalogAvailable.message;
        return false;
    }
    const auto historyFilters = borrowing.listLoans(op, {{"barcode_exact", barcode}, {"title", title}, {"status", "returned"}});
    const auto overdue = lib::OverdueService(db).listOverdue(op, {{"mode", "all"}, {"book_id", bookId}});
    if (!historyFilters.ok() || historyFilters.total < 3 || !overdue.ok()) {
        qCritical().noquote() << "Loan history and overdue query failed:" << historyFilters.message << overdue.message;
        return false;
    }
    QTemporaryDir output;
    lib::ImportExportService files(db);
    const auto csvPath = output.filePath(QStringLiteral("books.csv"));
    const auto xlsxPath = output.filePath(QStringLiteral("copies.xlsx"));
    const auto csv = files.exportBooks(op, csvPath);
    const auto xlsx = files.exportCopies(op, xlsxPath);
    const auto reimport = files.importCopies(op, xlsxPath);
    if (!output.isValid() || !csv.ok() || !xlsx.ok() || !reimport.ok()
        || QFileInfo(csvPath).size() == 0 || QFileInfo(xlsxPath).size() == 0) {
        qCritical().noquote() << "Catalog file round trip failed:" << csv.message << xlsx.message << reimport.message;
        return false;
    }
    const auto users = UserService().listUsers(op, {}, 1, 20);
    const auto restricted = UserService().listUsers(readerOp, {}, 1, 20);
    const auto param = ParamService().getIntParam(op, QStringLiteral("reservation_hold_days"));
    if (!users.ok() || users.total == 0 || restricted.code != lib::ErrorCode::NoPermission || !param.ok()) {
        qCritical().noquote() << "System administration checks failed:" << users.message << restricted.message << param.message;
        return false;
    }
    qInfo() << "Smoke test passed: staff circulation, reader overview, recommendations, renewal and access checks.";
    return true;
}
