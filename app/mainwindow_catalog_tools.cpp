#include "mainwindow.h"
#include "servicewidgets.h"
#include "catalogsearch.h"
#include "../common/database.h"
#include "../library-backend-a/src/services/BookService.h"
#include "../library-backend-a/src/services/CategoryService.h"
#include "../library-backend-a/src/services/CopyService.h"
#include "../library-backend-a/src/services/ImportExportService.h"
#include <QApplication>
#include <QFileDialog>
#include <QIntValidator>
#include <climits>
#include "../library-backend-a/src/services/AdvancedSearchService.h"
#include <QTabWidget>

using namespace ServiceWidgets;

void MainWindow::showBookDetails(qint64 bookId)
{
    if (!checkPermission(Permission::ViewBooks)) return;
    const auto db = Database::connection();
    const auto context = operatorContext();
    const auto book = lib::BookService(db).getBook(context, bookId);
    if (!book.ok()) {
        showStatus(book.message, false);
        return;
    }
    if (m_session.isReader() && book.data.value("status").toString() != QStringLiteral("active")) {
        showStatus(QStringLiteral("该书已下架"), false);
        return;
    }
    QDialog dialog(QApplication::activeModalWidget() ? QApplication::activeModalWidget() : this);
    dialog.setWindowTitle(book.data.value("title").toString());
    dialog.resize(810, 540);
    auto *dialogLayout = new QVBoxLayout(&dialog);
    auto *layout = addScrollableBody(dialogLayout);
    auto *profile = makePanel();
    auto *profileLayout = new QVBoxLayout(profile);
    profileLayout->setContentsMargins(20, 18, 20, 18);
    auto *profileHeader = new QHBoxLayout;
    profileHeader->addWidget(makeLabel(QStringLiteral("书本信息"), QStringLiteral("panelTitle")));
    profileHeader->addStretch();
    auto *toggleCopies = new QPushButton(QStringLiteral("展开馆藏副本"));
    toggleCopies->setObjectName(QStringLiteral("toggleBookCopies"));
    toggleCopies->setCheckable(true);
    profileHeader->addWidget(toggleCopies);
    profileLayout->addLayout(profileHeader);
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    profileLayout->addLayout(form);
    const Columns fields{{"作者", "author"}, {"ISBN", "isbn"}, {"分类", "category_name"}, {"出版社", "publisher"},
        {"出版日期", "publish_date"}, {"图书状态", "status_text"}, {"馆藏总数", "copy_total"}, {"可借数量", "copy_available"}, {"简介", "intro"}};
    for (const auto &field : fields) {
        const auto text = book.data.value(field.second).toString();
        auto *value = makeLabel(text.isEmpty() ? QStringLiteral("—") : text);
        value->setTextFormat(Qt::PlainText);
        if (field.second == QStringLiteral("intro")) value->setWordWrap(true);
        addFormRow(form, field.first, value);
    }
    auto *counts = makeLabel(QStringLiteral("借出 %1 册 · 待取 %2 册 · 维修 %3 册 · 遗失 %4 册")
        .arg(book.data.value("copy_borrowed").toInt()).arg(book.data.value("copy_reserved").toInt())
        .arg(book.data.value("copy_maintenance").toInt()).arg(book.data.value("copy_lost").toInt()), QStringLiteral("mutedText"));
    counts->setWordWrap(true);
    form->addRow(counts);
    layout->addWidget(profile);
    auto *copies = new ListPage(QStringLiteral("馆藏副本"), {{"条码", "barcode"}, {"位置", "location"},
        {"状态", "status_text"}, {"入藏日期", "acquired_date"}});
    copies->bind([db, context, bookId](int page) {
        return lib::CopyService(db).listCopiesByBook(context, bookId, page, ListPage::pageSize);
    });
    copies->setObjectName(QStringLiteral("bookCopies"));
    copies->hide();
    layout->addWidget(copies);
    connect(toggleCopies, &QPushButton::toggled, &dialog, [toggleCopies, copies, loaded = false](bool expanded) mutable {
        if (expanded && !loaded) {
            copies->load(1);
            loaded = true;
        }
        toggleCopies->setText(expanded ? QStringLiteral("收起馆藏副本") : QStringLiteral("展开馆藏副本"));
        copies->setVisible(expanded);
    });
    layout->addStretch();
    if (m_session.isReader() && book.data.value("copy_available").toInt() == 0) {
        auto *reserve = makePrimaryButton(QStringLiteral("预约这本书"));
        connect(reserve, &QPushButton::clicked, &dialog, [this, &dialog, bookId] {
            dialog.accept();
            reserveSelectedBook(bookId);
        });
        dialogLayout->addWidget(reserve, 0, Qt::AlignRight);
    }
    dialog.exec();
}

void MainWindow::editCatalogBook(qint64 bookId)
{
    if (!checkPermission(Permission::ManageBooks)) return;
    const auto db = Database::connection();
    lib::BookService books(db);
    QVariantMap existing;
    if (bookId > 0) {
        const auto book = books.getBook(operatorContext(), bookId);
        if (!book.ok()) { showStatus(book.message, false); return; }
        existing = book.data;
    }
    const auto categories = lib::CategoryService(db).listCategories(operatorContext(), {}, 1, 1000);
    if (!categories.ok()) { showStatus(categories.message, false); return; }
    Form form(this, bookId > 0 ? QStringLiteral("编辑图书") : QStringLiteral("新增图书"));
    const Columns fields{{"书名", "title"}, {"作者", "author"}, {"ISBN", "isbn"}, {"出版社", "publisher"},
        {"出版日期（YYYY-MM-DD）", "publish_date"}, {"简介", "intro"}, {"封面路径", "cover_path"}};
    QMap<QString, QLineEdit *> inputs;
    for (const auto &field : fields) inputs.insert(field.second, form.text(field.first, existing.value(field.second).toString()));
    auto *category = new QComboBox;
    for (const auto &item : categories.list) {
        const auto row = item.toMap();
        category->addItem(row.value("name").toString(), row.value("category_id"));
    }
    if (bookId > 0) category->setCurrentIndex(category->findData(existing.value("category_id")));
    addFormRow(form.layout, QStringLiteral("分类"), category);
    form.save = [&] {
        QVariantMap values{{"category_id", category->currentData()}};
        for (auto it = inputs.cbegin(); it != inputs.cend(); ++it) values.insert(it.key(), it.value()->text().trimmed());
        return bookId > 0 ? books.updateBook(operatorContext(), bookId, values) : books.addBook(operatorContext(), values);
    };
    if (form.exec() == QDialog::Accepted) {
        refreshAll();
        showStatus(form.result.message, true);
    }
}

QWidget *MainWindow::buildCatalogToolsPage()
{
    auto *tabs = new QTabWidget;
    tabs->setObjectName(QStringLiteral("catalogMaintenanceTabs"));
    auto *copies = new ListPage(QStringLiteral("馆藏副本"), {{"条码", "barcode"}, {"所属图书", "book_title"},
         {"馆藏位置", "location"}, {"状态", "status_text"}, {"入藏日期", "acquired_date"}});
    auto *bookFilter = copies->field(QStringLiteral("图书编号"));
    bookFilter->setValidator(new QIntValidator(1, INT_MAX, bookFilter));
    auto *barcodeFilter = copies->field(QStringLiteral("副本条码"));
    auto *locationFilter = copies->field(QStringLiteral("馆藏位置"));
    const QList<QPair<QString, QString>> copyStates{{"在馆可借", "available"}, {"借出", "borrowed"},
        {"预约保留", "reserved"}, {"维修中", "maintenance"}, {"遗失报损", "lost"}};
    auto allCopyStates = copyStates;
    allCopyStates.prepend({"全部状态", ""});
    auto *statusFilter = copies->choice(allCopyStates);
    copies->bind([=](int page) {
        QVariantMap filter{{"barcode", barcodeFilter->text()}, {"location", locationFilter->text()}, {"status", statusFilter->currentData()}};
        if (!bookFilter->text().isEmpty()) filter.insert("book_id", bookFilter->text().toLongLong());
        return lib::CopyService(Database::connection()).listCopies(operatorContext(), filter, page, ListPage::pageSize);
    });
    const auto editCopy = [=](bool adding) {
        if (!checkPermission(Permission::ManageBooks)) return;
        const auto row = copies->selected();
        const auto id = row.value("copy_id").toLongLong();
        if (!adding && id <= 0) { showStatus(QStringLiteral("请先选择副本"), false); return; }
        Form form(this, adding ? QStringLiteral("新增副本") : QStringLiteral("编辑副本"));
        auto *book = adding ? form.text(QStringLiteral("图书编号或 ISBN"), bookFilter->text()) : nullptr;
        auto *barcode = adding ? form.text(QStringLiteral("副本条码")) : nullptr;
        auto *location = form.text(QStringLiteral("馆藏位置"), row.value("location").toString());
        auto *date = form.text(QStringLiteral("入藏日期（YYYY-MM-DD）"), adding ? QString() : row.value("acquired_date").toString());
        form.save = [&, this] {
            const auto db = Database::connection();
            lib::CopyService service(db);
            if (!adding) return service.updateCopy(operatorContext(), id, {{"location", location->text()}, {"acquired_date", date->text()}});
            const auto input = book->text().trimmed();
            qint64 bookId = input.toLongLong();
            const auto match = lib::AdvancedSearchService(db).advancedSearch(operatorContext(), {{"isbn", input}}, QStringLiteral("title"), true, 1, 1);
            if (match.ok() && !match.list.isEmpty()) bookId = match.list.first().toMap().value("book_id").toLongLong();
            const auto acquired = QDate::fromString(date->text().trimmed(), Qt::ISODate);
            if (!date->text().trimmed().isEmpty() && !acquired.isValid())
                return lib::Result::fail(lib::ErrorCode::FormatError, QStringLiteral("入藏日期格式应为 YYYY-MM-DD"));
            return service.addCopy(operatorContext(), bookId, barcode->text(), location->text(), acquired);
        };
        if (form.exec() == QDialog::Accepted) { copies->load(); refreshAll(); showStatus(form.result.message, true); }
    };
    connect(copies->button(copies->actions, QStringLiteral("新增副本"), true), &QPushButton::clicked, this, [=] { editCopy(true); });
    connect(copies->button(copies->actions, QStringLiteral("编辑副本")), &QPushButton::clicked, this, [=] { editCopy(false); });
    connect(copies->button(copies->actions, QStringLiteral("维护状态")), &QPushButton::clicked, this, [=] {
        if (!checkPermission(Permission::ManageBooks)) return;
        const auto row = copies->selected();
        const auto id = row.value("copy_id").toLongLong();
        if (id <= 0) { showStatus(QStringLiteral("请先选择副本"), false); return; }
        Form form(this, QStringLiteral("维护副本状态"));
        auto *states = new QComboBox;
        for (const auto &state : copyStates) states->addItem(state.first, state.second);
        states->setCurrentIndex(states->findData(row.value("status")));
        addFormRow(form.layout, QStringLiteral("新状态"), states);
        form.save = [&, this] {
            const auto current = row.value("status").toString();
            const auto target = states->currentData().toString();
            if (current == target) return lib::Result::success(QStringLiteral("状态未变化"));
            if (QStringList{"borrowed", "reserved"}.contains(current) || QStringList{"borrowed", "reserved"}.contains(target))
                return lib::Result::fail(lib::ErrorCode::IllegalStatusTransition, QStringLiteral("借出和预约保留由借还及预约业务办理"));
            return lib::CopyService(Database::connection()).changeCopyStatus(operatorContext(), id, target);
        };
        if (form.exec() == QDialog::Accepted) { copies->load(); refreshAll(); showStatus(form.result.message, true); }
    });
    tabs->addTab(copies, QStringLiteral("副本管理"));
    auto *categories = new ListPage(QStringLiteral("图书分类"), {{"分类名称", "name"}, {"说明", "description"}, {"图书数", "book_count"}});
    auto *keyword = categories->field(QStringLiteral("分类名称"));
    categories->bind([=](int page) {
        return lib::CategoryService(Database::connection()).listCategories(operatorContext(), keyword->text(), page, ListPage::pageSize);
    });
    const auto editCategory = [=](bool adding) {
        if (!checkPermission(Permission::ManageBooks)) return;
        const auto row = categories->selected();
        const auto id = row.value("category_id").toLongLong();
        if (!adding && id <= 0) { showStatus(QStringLiteral("请先选择分类"), false); return; }
        Form form(this, adding ? QStringLiteral("新增分类") : QStringLiteral("编辑分类"));
        auto *name = form.text(QStringLiteral("分类名称"), adding ? QString() : row.value("name").toString());
        auto *description = form.text(QStringLiteral("说明"), adding ? QString() : row.value("description").toString());
        form.save = [&] {
            lib::CategoryService service(Database::connection());
            const QVariantMap fields{{"name", name->text()}, {"description", description->text()}};
            return adding ? service.addCategory(operatorContext(), fields) : service.updateCategory(operatorContext(), id, fields);
        };
        if (form.exec() == QDialog::Accepted) { categories->load(); refreshBooks(); showStatus(form.result.message, true); }
    };
    connect(categories->button(categories->actions, QStringLiteral("新增分类"), true), &QPushButton::clicked, this, [=] { editCategory(true); });
    connect(categories->button(categories->actions, QStringLiteral("编辑分类")), &QPushButton::clicked, this, [=] { editCategory(false); });
    connect(categories->button(categories->actions, QStringLiteral("删除分类")), &QPushButton::clicked, this, [=] {
        if (!checkPermission(Permission::ManageBooks)) return;
        const auto row = categories->selected();
        if (row.isEmpty()) { showStatus(QStringLiteral("请先选择分类"), false); return; }
        if (!confirm(this, QStringLiteral("删除分类「%1」？").arg(row.value("name").toString()))) return;
        const auto result = lib::CategoryService(Database::connection()).deleteCategory(operatorContext(), row.value("category_id").toLongLong());
        if (result.ok()) { categories->load(); refreshBooks(); }
        showStatus(result.message, result.ok());
    });
    tabs->addTab(categories, QStringLiteral("分类管理"));
    auto *transfer = makePanel();
    auto *layout = new QVBoxLayout(transfer);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->addWidget(makeLabel(QStringLiteral("馆藏数据导入与导出"), QStringLiteral("panelTitle")));
    layout->addWidget(makeLabel(QStringLiteral("支持 CSV 和 Excel。批量导入前可先导出同类数据，查看表头和填写格式。"), QStringLiteral("mutedText")));
    for (const bool bookMode : {true, false}) {
        auto *row = new QHBoxLayout;
        for (const bool importing : {true, false}) {
            const QString title = (importing ? QStringLiteral("导入") : QStringLiteral("导出")) + (bookMode ? QStringLiteral("图书") : QStringLiteral("副本"));
            auto *button = new QPushButton(title);
            row->addWidget(button);
            connect(button, &QPushButton::clicked, this, [=] {
                if (!checkPermission(importing ? Permission::ManageBooks : Permission::ViewBooks)) return;
                const QString filter = QStringLiteral("Excel (*.xlsx);;CSV (*.csv)");
                QString selected;
                auto path = importing ? QFileDialog::getOpenFileName(this, title, {}, filter)
                                      : QFileDialog::getSaveFileName(this, title, {}, filter, &selected);
                if (path.isEmpty()) return;
                if (!importing && !path.endsWith(".csv", Qt::CaseInsensitive) && !path.endsWith(".xlsx", Qt::CaseInsensitive))
                    path += selected.startsWith("CSV") ? QStringLiteral(".csv") : QStringLiteral(".xlsx");
                lib::ImportExportService service(Database::connection());
                const auto op = operatorContext();
                lib::Result result;
                if (importing) result = bookMode ? service.importBooks(op, path) : service.importCopies(op, path);
                else result = bookMode ? service.exportBooks(op, path) : service.exportCopies(op, path);
                QMessageBox feedback(result.ok() ? QMessageBox::Information : QMessageBox::Warning, title, result.message,
                                     QMessageBox::Ok, this);
                feedback.setTextFormat(Qt::PlainText);
                QStringList errors;
                for (const auto &item : result.list) {
                    const auto line = item.toMap();
                    errors.append(QStringLiteral("第 %1 行：%2").arg(line.value("row").toString(), line.value("reason").toString()));
                }
                if (!errors.isEmpty()) feedback.setDetailedText(errors.join('\n'));
                feedback.exec();
                if (importing && result.ok()) { copies->load(); categories->load(); refreshAll(); }
            });
        }
        row->addStretch();
        layout->addLayout(row);
    }
    layout->addStretch();
    tabs->addTab(transfer, QStringLiteral("导入与导出"));
    m_loadCatalogTools = [tabs, copies, categories] {
        if (tabs->currentIndex() == 0) copies->load();
        if (tabs->currentIndex() == 1) categories->load();
    };
    connect(tabs, &QTabWidget::currentChanged, this, [this] { m_loadCatalogTools(); });
    return tabs;
}
