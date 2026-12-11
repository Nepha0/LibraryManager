#include "RecommendService.h"

#include <QSqlError>

namespace lib {

RecommendService::RecommendService(QSqlDatabase db)
    : m_db(db) {}

Result RecommendService::recommend(const OperatorContext& op, qint64 readerId)
{
    if (!op.authenticated)
        return Result::fail(ErrorCode::NotAuthenticated, QStringLiteral("未登录"));
    if (readerId <= 0)
        return Result::fail(ErrorCode::MissingField, QStringLiteral("缺少读者"));

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT user_id FROM readers WHERE id = ?"));
    query.addBindValue(readerId);
    if (!query.exec())
        return Result::fail(ErrorCode::DbError, QStringLiteral("查询读者失败"));
    if (!query.next())
        return Result::fail(ErrorCode::ForeignKeyNotFound, QStringLiteral("读者不存在"));
    if (op.role == Role::Reader && (op.userId <= 0 || query.value(0).toLongLong() != op.userId))
        return Result::fail(ErrorCode::NoPermission, QStringLiteral("只可查看本人的推荐"));
    query.finish();

    query.prepare(QStringLiteral(
        "SELECT b.id, b.isbn, b.title, b.author, b.publisher, b.publish_date, c.name, "
        "       stock.copy_total, stock.available_count, stock.locations "
        "FROM books b "
        "LEFT JOIN categories c ON c.id = b.category_id "
        "JOIN (SELECT book_id, COUNT(*) AS copy_total, "
        "             SUM(CASE WHEN status = 'available' THEN 1 ELSE 0 END) AS available_count, "
        "             GROUP_CONCAT(DISTINCT NULLIF(location, '')) AS locations "
        "      FROM book_copies GROUP BY book_id) stock ON stock.book_id = b.id "
        "LEFT JOIN (SELECT past.category_id, COUNT(*) AS frequency "
        "           FROM loans hist JOIN books past ON past.id = hist.book_id "
        "           WHERE hist.reader_id = ? AND hist.returned_at IS NOT NULL "
        "                 AND past.category_id IS NOT NULL "
        "           GROUP BY past.category_id ORDER BY frequency DESC, past.category_id LIMIT 3"
        "          ) preference ON preference.category_id = b.category_id "
        "LEFT JOIN (SELECT book_id, COUNT(*) AS frequency FROM loans "
        "           WHERE borrowed_at >= ? GROUP BY book_id) popular ON popular.book_id = b.id "
        "WHERE b.status = 'active' AND stock.available_count > 0 "
        "  AND (preference.frequency IS NOT NULL OR popular.frequency IS NOT NULL) "
        "  AND NOT EXISTS (SELECT 1 FROM loans seen WHERE seen.reader_id = ? AND seen.book_id = b.id) "
        "ORDER BY COALESCE(preference.frequency, 0) DESC, COALESCE(popular.frequency, 0) DESC, b.id "
        "LIMIT 10"));
    query.addBindValue(readerId);
    query.addBindValue(QDate::currentDate().addDays(-90));
    query.addBindValue(readerId);
    if (!query.exec())
        return Result::fail(ErrorCode::DbError, QStringLiteral("查询推荐图书失败：%1").arg(query.lastError().text()));

    Result result = Result::success();
    while (query.next()) {
        result.list.append(QVariantMap{
            {QStringLiteral("book_id"), query.value(0)},
            {QStringLiteral("isbn"), query.value(1)},
            {QStringLiteral("title"), query.value(2)},
            {QStringLiteral("author"), query.value(3)},
            {QStringLiteral("publisher"), query.value(4)},
            {QStringLiteral("publish_date"), query.value(5)},
            {QStringLiteral("category_name"), query.value(6)},
            {QStringLiteral("copy_total"), query.value(7).toInt()},
            {QStringLiteral("available_count"), query.value(8).toInt()},
            {QStringLiteral("locations_text"), query.value(9).toString().split(QLatin1Char(','), Qt::SkipEmptyParts).join(QStringLiteral("、"))},
            {QStringLiteral("borrowable"), true},
            {QStringLiteral("status_text"), QStringLiteral("可借")}
        });
    }
    result.total = result.list.size();
    return result;
}

} // namespace lib
