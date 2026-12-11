#include "mainwindow.h"
#include "windowwidgets.h"
#include "catalogsearch.h"
#include "servicewidgets.h"
#include "../library-backend-a/src/services/CategoryService.h"
#include "../common/database.h"
#include "../library-backend-a/src/services/BookService.h"

#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QFrame>
#include <QSignalBlocker>

using namespace WindowWidgets;

QWidget *MainWindow::buildBooksPage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    auto *formPanel = makePanel();
    auto *formLayout = new QVBoxLayout(formPanel);
    formLayout->setContentsMargins(20, 18, 20, 18);
    formLayout->addWidget(makeLabel(QStringLiteral("新增馆藏"),
                                    QStringLiteral("panelTitle")));
    formLayout->addWidget(makeLabel(
        QStringLiteral("同时生成实体册，新书可直接进入借阅流程。"),
        QStringLiteral("mutedText")));

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(8);
    m_bookTitle = new QLineEdit;
    m_bookTitle->setPlaceholderText(QStringLiteral("例如：数据结构"));
    m_bookAuthor = new QLineEdit;
    m_bookAuthor->setPlaceholderText(QStringLiteral("作者"));
    m_bookIsbn = new QLineEdit;
    m_bookIsbn->setPlaceholderText(QStringLiteral("唯一 ISBN"));
    m_bookCategory = new QComboBox;
    m_bookCopyCount = new QSpinBox;
    m_bookCopyCount->setRange(1, 50);
    m_bookCopyCount->setSuffix(QStringLiteral(" 册"));
    auto *addButton = makePrimaryButton(QStringLiteral("保存并入藏"));
    grid->addWidget(makeLabel(QStringLiteral("书名"),
                              QStringLiteral("fieldLabel")), 0, 0);
    grid->addWidget(makeLabel(QStringLiteral("作者"),
                              QStringLiteral("fieldLabel")), 0, 2);
    grid->addWidget(makeLabel(QStringLiteral("ISBN"),
                              QStringLiteral("fieldLabel")), 0, 4);
    grid->addWidget(m_bookTitle, 1, 0, 1, 2);
    grid->addWidget(m_bookAuthor, 1, 2, 1, 2);
    grid->addWidget(m_bookIsbn, 1, 4, 1, 2);
    grid->addWidget(makeLabel(QStringLiteral("分类"),
                              QStringLiteral("fieldLabel")), 2, 0);
    grid->addWidget(makeLabel(QStringLiteral("复本数"),
                              QStringLiteral("fieldLabel")), 2, 2);
    grid->addWidget(m_bookCategory, 3, 0, 1, 2);
    grid->addWidget(m_bookCopyCount, 3, 2);
    grid->addWidget(addButton, 3, 4, 1, 2);
    grid->setColumnStretch(0, 2);
    grid->setColumnStretch(2, 2);
    grid->setColumnStretch(4, 2);
    formLayout->addLayout(grid);
    layout->addWidget(formPanel);

    auto *catalogPanel = makePanel();
    auto *catalogLayout = new QVBoxLayout(catalogPanel);
    catalogLayout->setContentsMargins(20, 18, 20, 18);
    auto *catalogHeader = new QHBoxLayout;
    catalogHeader->addWidget(makeLabel(QStringLiteral("馆藏目录"),
                                       QStringLiteral("panelTitle")));
    catalogHeader->addStretch();
    m_bookSearch = new QLineEdit;
    m_bookSearch->setPlaceholderText(QStringLiteral("搜索书名、作者或 ISBN"));
    m_bookSearch->setMaximumWidth(290);
    catalogHeader->addWidget(m_bookSearch);
    auto *searchButton = new QPushButton(QStringLiteral("查询"));
    auto *reserveButton = new QPushButton(QStringLiteral("预约所选图书"));
    catalogHeader->addWidget(searchButton);
    catalogHeader->addWidget(reserveButton);
    auto *tools = new QHBoxLayout;
    auto *advanced = new QPushButton(QStringLiteral("高级检索"));
    auto *detail = new QPushButton(QStringLiteral("查看详情"));
    auto *edit = new QPushButton(QStringLiteral("编辑图书"));
    auto *off = new QPushButton(QStringLiteral("下架图书"));
    auto *remove = new QPushButton(QStringLiteral("删除图书"));
    for (auto *button : {advanced, detail, edit, off, remove}) tools->addWidget(button);
    tools->addStretch();
    m_catalogCategoryFilter = new QComboBox;
    tools->addWidget(m_catalogCategoryFilter);
    m_catalogPublisherFilter = new QLineEdit;
    m_catalogPublisherFilter->setPlaceholderText(QStringLiteral("按出版社筛选"));
    tools->addWidget(m_catalogPublisherFilter);
    m_catalogStatusFilter = new QComboBox;
    m_catalogStatusFilter->addItem(QStringLiteral("全部状态"), QString());
    m_catalogStatusFilter->addItem(QStringLiteral("在架"), QStringLiteral("active"));
    m_catalogStatusFilter->addItem(QStringLiteral("已下架"), QStringLiteral("shelved_off"));
    tools->addWidget(m_catalogStatusFilter);
    catalogLayout->addLayout(catalogHeader);
    catalogLayout->addLayout(tools);
    m_booksTable = makeTable({
        QStringLiteral("书名"), QStringLiteral("作者"),
        QStringLiteral("ISBN"), QStringLiteral("分类"),
        QStringLiteral("馆藏"), QStringLiteral("可借"), QStringLiteral("状态")
    });
    catalogLayout->addWidget(m_booksTable);
    auto *pager = new QHBoxLayout;
    m_catalogPageLabel = makeLabel({}, QStringLiteral("mutedText"));
    m_catalogPrevious = new QPushButton(QStringLiteral("上一页"));
    m_catalogNext = new QPushButton(QStringLiteral("下一页"));
    pager->addWidget(m_catalogPageLabel, 1);
    pager->addWidget(m_catalogPrevious);
    pager->addWidget(m_catalogNext);
    catalogLayout->addLayout(pager);
    layout->addWidget(catalogPanel, 1);

    connect(addButton, &QPushButton::clicked, this, &MainWindow::addBook);
    connect(m_bookIsbn, &QLineEdit::returnPressed, this, &MainWindow::addBook);
    const auto search = [this] { m_catalogPage = 1; refreshBooks(); };
    connect(m_bookSearch, &QLineEdit::returnPressed, this, search);
    connect(m_catalogPublisherFilter, &QLineEdit::returnPressed, this, search);
    connect(searchButton, &QPushButton::clicked, this, search);
    connect(m_catalogCategoryFilter, qOverload<int>(&QComboBox::currentIndexChanged), this, search);
    connect(m_catalogStatusFilter, qOverload<int>(&QComboBox::currentIndexChanged), this, search);
    connect(m_catalogPrevious, &QPushButton::clicked, this, [this] { --m_catalogPage; refreshBooks(); });
    connect(m_catalogNext, &QPushButton::clicked, this, [this] { ++m_catalogPage; refreshBooks(); });
    connect(reserveButton, &QPushButton::clicked, this, [this] { reserveSelectedBook(selectedId(m_booksTable)); });
    const auto details = [this] {
        const auto id = selectedId(m_booksTable);
        if (id > 0) showBookDetails(id);
    };
    connect(m_booksTable, &QTableWidget::cellDoubleClicked, this, details);
    connect(detail, &QPushButton::clicked, this, details);
    connect(advanced, &QPushButton::clicked, this, [this] {
        openAdvancedCatalog(this, operatorContext(), [this](qint64 id) { showBookDetails(id); });
    });
    connect(edit, &QPushButton::clicked, this, [this] {
        const auto id = selectedId(m_booksTable);
        if (id > 0) editCatalogBook(id);
        else showStatus(QStringLiteral("请先选择图书"), false);
    });
    const auto change = [this](bool deleting) {
        if (!checkPermission(Permission::ManageBooks)) return;
        const auto id = selectedId(m_booksTable);
        if (id <= 0) { showStatus(QStringLiteral("请先选择图书"), false); return; }
        lib::BookService service(Database::connection());
        const auto op = operatorContext();
        const auto row = service.getBook(op, id);
        if (!row.ok()) { showStatus(row.message, false); return; }
        const QString action = deleting ? QStringLiteral("删除") : QStringLiteral("下架");
        if (!ServiceWidgets::confirm(this, QStringLiteral("%1图书「%2」？").arg(action, row.data.value("title").toString()))) return;
        const auto result = deleting ? service.deleteBook(op, id) : service.shelveOff(op, id);
        if (result.ok()) refreshAll();
        else QMessageBox::warning(this, action, result.message);
        showStatus(result.message, result.ok());
    };
    connect(off, &QPushButton::clicked, this, [change] { change(false); });
    connect(remove, &QPushButton::clicked, this, [change] { change(true); });
    auto *fullForm = new QPushButton(QStringLiteral("新增完整书目"));
    grid->addWidget(fullForm, 3, 3);
    connect(fullForm, &QPushButton::clicked, this, [this] { editCatalogBook(); });
    return page;
}

void MainWindow::addBook()
{
    QString error;
    if (!m_bookService.addBook(
            m_session, m_bookTitle->text(), m_bookAuthor->text(),
            m_bookIsbn->text(), m_bookCategory->currentText(),
            m_bookCopyCount->value(), &error)) {
        QMessageBox::warning(this, QStringLiteral("无法新增馆藏"), error);
        return;
    }
    const QString title = m_bookTitle->text().trimmed();
    m_bookTitle->clear();
    m_bookAuthor->clear();
    m_bookIsbn->clear();
    m_bookCopyCount->setValue(1);
    m_bookTitle->setFocus();
    refreshAll();
    showStatus(QStringLiteral("《%1》已完成入藏").arg(title), true);
}

void MainWindow::refreshBooks()
{
    QString error;
    const QString currentCategory = m_bookCategory->currentText();
    m_bookCategory->clear();
    m_bookCategory->addItems(m_bookService.categories(m_session, &error));
    const int categoryIndex = m_bookCategory->findText(currentCategory);
    if (categoryIndex >= 0) {
        m_bookCategory->setCurrentIndex(categoryIndex);
    }

    m_booksTable->setRowCount(0);
    if (!checkPermission(Permission::ViewBooks)) {
        return;
    }
    lib::BookService service(Database::connection());
    const QSignalBlocker blocker(m_catalogCategoryFilter);
    const auto categoryId = m_catalogCategoryFilter->currentData().toLongLong();
    m_catalogCategoryFilter->clear();
    m_catalogCategoryFilter->addItem(QStringLiteral("全部分类"), qint64(0));
    const auto categories = lib::CategoryService(Database::connection()).listCategories(operatorContext(), {}, 1, 1000);
    for (const auto &item : categories.list) {
        const auto category = item.toMap();
        m_catalogCategoryFilter->addItem(category.value("name").toString(), category.value("category_id").toLongLong());
    }
    m_catalogCategoryFilter->setCurrentIndex(qMax(0, m_catalogCategoryFilter->findData(categoryId)));
    QVariantMap filter{{"keyword", m_bookSearch->text()}, {"publisher", m_catalogPublisherFilter->text()},
                       {"status", m_catalogStatusFilter->currentData()}};
    if (m_catalogCategoryFilter->currentData().toLongLong() > 0)
        filter.insert("category_id", m_catalogCategoryFilter->currentData());
    constexpr int pageSize = ServiceWidgets::ListPage::pageSize;
    m_catalogPage = qMax(1, m_catalogPage);
    auto result = service.listBooks(operatorContext(), filter, m_catalogPage, pageSize);
    const int last = qMax(1, (result.total + pageSize - 1) / pageSize);
    if (result.ok() && m_catalogPage > last) {
        m_catalogPage = last;
        result = service.listBooks(operatorContext(), filter, m_catalogPage, pageSize);
    }
    m_catalogPrevious->setEnabled(result.ok() && m_catalogPage > 1);
    m_catalogNext->setEnabled(result.ok() && m_catalogPage < last);
    m_catalogPageLabel->setText(result.ok() ? (result.total == 0 ? QStringLiteral("没有符合条件的图书")
        : QStringLiteral("第 %1 / %2 页 · 共 %3 本").arg(m_catalogPage).arg(last).arg(result.total)) : result.message);
    if (!result.ok()) {
        showStatus(result.message, false);
        return;
    }
    const auto &books = result.list;
    m_booksTable->setRowCount(books.size());
    for (int row = 0; row < books.size(); ++row) {
        const auto book = books.at(row).toMap();
        const QStringList columns{QStringLiteral("title"), QStringLiteral("author"),
            QStringLiteral("isbn"), QStringLiteral("category_name"),
            QStringLiteral("copy_total"), QStringLiteral("copy_available"), QStringLiteral("status_text")};
        for (int column = 0; column < columns.size(); ++column) {
            m_booksTable->setItem(row, column, new QTableWidgetItem(book.value(columns.at(column)).toString()));
        }
        m_booksTable->item(row, 0)->setData(Qt::UserRole, book.value(QStringLiteral("book_id")));
    }
}
