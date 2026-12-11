#include "catalogsearch.h"
#include "servicewidgets.h"
#include "../common/database.h"
#include "../library-backend-a/src/services/AdvancedSearchService.h"
#include "../library-backend-a/src/services/CategoryService.h"
#include <QApplication>
#include <QClipboard>
#include <QListWidget>
#include <QGridLayout>
#include <QIntValidator>
#include <QRegularExpression>
#include <QShortcut>
#include <QSignalBlocker>

using namespace ServiceWidgets;

void openAdvancedCatalog(QWidget *parent, const lib::OperatorContext &op,
                         const std::function<void(qint64)> &details)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QStringLiteral("图书高级检索"));
    dialog.resize(960, 680);
    auto *layout = addScrollableBody(new QVBoxLayout(&dialog));
    auto *toggle = new QPushButton(QStringLiteral("显示／隐藏筛选条件"));
    layout->addWidget(toggle);
    auto *conditions = makePanel();
    auto *form = new QFormLayout(conditions);
    layout->addWidget(conditions);
    QObject::connect(toggle, &QPushButton::clicked, conditions, [conditions] {
        conditions->setVisible(conditions->isHidden());
    });
    auto *fields = new QWidget;
    auto *grid = new QGridLayout(fields);
    const QList<QPair<QString, QString>> definitions{
        {"titles", "书名"}, {"authors", "作者"}, {"isbn", "ISBN"}, {"publishers", "出版社"},
        {"locations", "馆藏位置"}, {"yearFrom", "最早出版年"}, {"yearTo", "最晚出版年"}};
    QMap<QString, QLineEdit *> inputs;
    for (int i = 0; i < definitions.size(); ++i) {
        const auto &field = definitions.at(i);
        auto *input = new QLineEdit;
        if (field.first.startsWith(QStringLiteral("year")))
            input->setValidator(new QIntValidator(1, 9999, input));
        grid->addWidget(makeLabel(field.second, QStringLiteral("fieldLabel")), i / 3 * 2, i % 3);
        grid->addWidget(input, i / 3 * 2 + 1, i % 3);
        inputs.insert(field.first, input);
    }
    form->addRow(fields);
    auto *categories = new QListWidget;
    categories->setMaximumHeight(68);
    categories->setFlow(QListView::LeftToRight);
    categories->setWrapping(true);
    auto *copyCategory = new QShortcut(QKeySequence::Copy, categories);
    copyCategory->setContext(Qt::WidgetShortcut);
    QObject::connect(copyCategory, &QShortcut::activated, categories, [categories] {
        if (const auto *item = categories->currentItem())
            QApplication::clipboard()->setText(item->text());
    });
    lib::CategoryService categoryService(Database::connection());
    const auto categoryResult = categoryService.listCategories(op, {}, 1, 1000);
    for (const auto &value : categoryResult.list) {
        const auto category = value.toMap();
        auto *item = new QListWidgetItem(category.value("name").toString(), categories);
        item->setData(Qt::UserRole, category.value("category_id"));
        item->setCheckState(Qt::Unchecked);
    }
    addFormRow(form, QStringLiteral("分类（多选）"), categories);
    if (!categoryResult.ok()) form->addRow(makeLabel(categoryResult.message));
    auto *results = new ListPage(QStringLiteral("检索结果"), {
        {"书名", "title"}, {"作者", "author"}, {"ISBN", "isbn"}, {"出版社", "publisher"},
        {"分类", "category_name"}, {"可借数量", "available_count"}, {"馆藏状态", "status_text"}, {"馆藏位置", "locations_text"}});
    auto *availability = results->choice({{"全部馆藏状态", ""}, {"可借", "AVAILABLE"}, {"不可借", "UNAVAILABLE"}});
    auto *sort = results->choice({{"书名升序", "title"}, {"出版日期降序", "publish_date"}, {"可借量降序", "available"}});
    auto *tags = new QListWidget;
    tags->setFlow(QListView::LeftToRight);
    tags->setWrapping(true);
    tags->setMaximumHeight(88);
    tags->setSelectionMode(QAbstractItemView::NoSelection);
    tags->setObjectName(QStringLiteral("activeCatalogFilters"));
    layout->addWidget(tags);
    const auto addTag = [tags, results](const QString &label, const std::function<void()> &remove) {
        auto *button = new QPushButton(label + QStringLiteral(" ×"));
        button->setToolTip(QStringLiteral("移除该筛选条件"));
        auto *item = new QListWidgetItem(tags);
        item->setSizeHint(button->sizeHint());
        tags->setItemWidget(item, button);
        QObject::connect(button, &QPushButton::clicked, results, [results, remove] {
            remove();
            results->load(1);
        });
    };
    results->bind([&, results](int page) {
        tags->clear();
        QVariantMap filter;
        for (auto it = inputs.cbegin(); it != inputs.cend(); ++it) {
            const auto text = it.value()->text().trimmed();
            if (text.isEmpty()) continue;
            if (it.key().startsWith(QStringLiteral("year"))) filter.insert(it.key(), text.toInt());
            else if (it.key() == QStringLiteral("isbn")) filter.insert(it.key(), text);
            else filter.insert(it.key(), text.split(QRegularExpression(QStringLiteral("\\s*[,，、;；]\\s*")), Qt::SkipEmptyParts));
        }
        for (const auto &field : definitions) {
            if (!filter.contains(field.first)) continue;
            auto *input = inputs.value(field.first);
            const auto terms = filter.value(field.first).toStringList();
            if (terms.size() > 1) {
                for (const auto &term : terms) {
                    addTag(field.second + QStringLiteral(" · ") + term, [input, terms, term] {
                        auto rest = terms;
                        rest.removeAll(term);
                        input->setText(rest.join(QStringLiteral("，")));
                    });
                }
            } else {
                addTag(field.second + QStringLiteral(" · ") + input->text().trimmed(), [input] { input->clear(); });
            }
        }
        QVariantList ids;
        for (int i = 0; i < categories->count(); ++i) {
            auto *item = categories->item(i);
            if (item->checkState() == Qt::Checked) {
                ids.append(item->data(Qt::UserRole));
                addTag(QStringLiteral("分类 · ") + item->text(), [item] { item->setCheckState(Qt::Unchecked); });
            }
        }
        if (!ids.isEmpty()) filter.insert("categoryIds", ids);
        if (availability->currentIndex() > 0) {
            filter.insert("copyStatus", availability->currentData());
            addTag(QStringLiteral("馆藏状态 · ") + availability->currentText(), [availability] {
                const QSignalBlocker blocker(availability);
                availability->setCurrentIndex(0);
            });
        }
        tags->setVisible(tags->count() > 0);
        return lib::AdvancedSearchService(Database::connection()).advancedSearch(
            op, filter, sort->currentData().toString(), sort->currentIndex() == 0, page, ListPage::pageSize);
    });
    QObject::connect(results->button(results->actions, QStringLiteral("重置条件")), &QPushButton::clicked, &dialog, [&] {
        for (auto *input : inputs) input->clear();
        for (int i = 0; i < categories->count(); ++i) categories->item(i)->setCheckState(Qt::Unchecked);
        const QSignalBlocker availabilityBlock(availability);
        const QSignalBlocker sortBlock(sort);
        availability->setCurrentIndex(0);
        sort->setCurrentIndex(0);
        results->load(1);
    });
    const auto showDetails = [&, results] {
        const auto id = results->selected().value("book_id").toLongLong();
        if (id > 0) details(id);
    };
    QObject::connect(results->button(results->actions, QStringLiteral("查看详情")), &QPushButton::clicked, &dialog, showDetails);
    QObject::connect(results->table, &QTableWidget::cellDoubleClicked, &dialog, showDetails);
    for (auto *input : inputs)
        QObject::connect(input, &QLineEdit::returnPressed, &dialog, [results] { results->load(1); });
    layout->addWidget(results, 1);
    results->load(1);
    dialog.exec();
}
