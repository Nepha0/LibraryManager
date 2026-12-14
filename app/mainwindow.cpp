#include "folio.h"
#include "mainwindow.h"
#include "windowwidgets.h"
#include "../library-backend-b/src/auth/userservice.h"
#include "../common/database.h"
#include "../library-backend-c/src/services/PersonalService.h"
#include "../library-backend-b/src/auth/permissionservice.h"

#include <QDateTime>
#include <QDebug>
#include <QEasingCurve>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPropertyAnimation>
#include <QScrollArea>
#include <QPushButton>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyle>
#include <QTableWidget>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

using namespace WindowWidgets;

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("图书管理系统"));
    resize(1280, 800);
    setMinimumSize(800, 450);

    m_rootStack = new QStackedWidget(this);
    m_rootStack->addWidget(buildLoginPage());
    m_rootStack->setCurrentIndex(0);
    setCentralWidget(m_rootStack);
    m_toast = new ToastNotification(this);
    m_statusLabel = makeLabel(QStringLiteral("系统就绪"), QStringLiteral("statusText"));
    m_statusLabel->setTextFormat(Qt::PlainText);
    m_statusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_statusLabel->setIndent(8);
    statusBar()->addWidget(m_statusLabel, 1);
    auto *reservationTimer = new QTimer(this);
    connect(reservationTimer, &QTimer::timeout, this, &MainWindow::processExpiredReservations);
    reservationTimer->start(60000);
}

bool MainWindow::selectStaffPage(const QString &name)
{
    if (!m_staffShell || !m_navigation) return false;
    const auto matches = m_navigation->findItems(name, Qt::MatchExactly);
    if (matches.size() != 1) return false;
    m_navigation->setCurrentItem(matches.front());
    return true;
}

bool MainWindow::openDemoSession()
{
    m_usernameEdit->setText(QStringLiteral("admin"));
    m_passwordEdit->setText(QStringLiteral("admin123"));
    handleLogin();
    if (!m_staffShell || m_rootStack->currentWidget() != m_staffShell) return false;
    const auto checkTabs = [this](const QString &page, const QString &name,
                                               const QList<int> &minimumRows) {
        if (!selectStaffPage(page)) return false;
        auto *tabs = m_pages->currentWidget()->findChild<QTabWidget *>(name);
        if (!tabs) return false;
        for (int index = 0; index < minimumRows.size(); ++index) {
            tabs->setCurrentIndex(index);
            auto *table = tabs->currentWidget()->findChild<QTableWidget *>();
            if (!table || table->rowCount() < minimumRows.at(index)) {
                qCritical() << "UI smoke test failed on" << page << tabs->tabText(index);
                return false;
            }
        }
        return true;
    };
    if (!checkTabs(QStringLiteral("馆藏维护"), QStringLiteral("catalogMaintenanceTabs"), {1, 1})
        || !checkTabs(QStringLiteral("借阅与逾期记录"), QStringLiteral("loanQueryTabs"), {0, 0})
        || !checkTabs(QStringLiteral("系统管理"), QStringLiteral("systemManagementTabs"), {2, 5, 0})
        || !selectStaffPage(QStringLiteral("预约管理"))
        || !m_pages->currentWidget()->findChild<QWidget *>(QStringLiteral("reservationManagement"))) {
        return false;
    }
    const auto username = QStringLiteral("ui_staff_%1").arg(QDateTime::currentMSecsSinceEpoch());
    const auto password = QStringLiteral("smokeStaff123");
    const auto created = UserService().addUser(operatorContext(), {{"username", username}, {"password", password},
        {"display_name", QStringLiteral("界面测试馆员")}, {"role", QStringLiteral("librarian")}});
    if (!created.ok()) {
        qCritical().noquote() << created.message;
        return false;
    }
    handleLogout();
    m_usernameEdit->setText(username);
    m_passwordEdit->setText(password);
    handleLogin();
    return m_staffShell && m_session.isAuthenticated() && !m_session.isAdmin()
        && m_navigation->findItems(QStringLiteral("系统管理"), Qt::MatchExactly).isEmpty()
        && selectStaffPage(QStringLiteral("馆藏维护"));
}

bool MainWindow::checkReaderDemoSession()
{
    m_usernameEdit->setText(QStringLiteral("reader"));
    m_passwordEdit->setText(QStringLiteral("reader123"));
    handleLogin();
    if (!m_session.isReader() || !m_readerPortal
        || m_rootStack->currentWidget() != m_readerPortal) {
        return false;
    }
    const auto keyword = m_readerPortal->findChild<QLineEdit *>(QStringLiteral("readerSearchKeyword"));
    const auto results = m_readerPortal->findChild<QTableWidget *>(QStringLiteral("readerSearchResults"));
    if (m_readerPortal->pages->count() != 7 || !keyword || !results) {
        return false;
    }
    m_readerPortal->navigation->setCurrentRow(m_readerPortal->pages->count() - 1);
    keyword->setText(QStringLiteral("DEMO-CATALOG-001"));
    keyword->returnPressed();
    const bool foundSample = results->rowCount() == 1
        && results->item(0, 0)->text() == QStringLiteral("雾港来信");
    handleLogout();
    return foundSample && !m_session.isAuthenticated() && m_rootStack->currentIndex() == 0;
}

QWidget *MainWindow::buildLoginPage()
{
    auto *page = new QWidget;
    page->setObjectName(QStringLiteral("loginPage"));
    auto *outer = new QVBoxLayout(page);
    outer->setContentsMargins(24, 24, 24, 24);
    auto *content = makePanel(QStringLiteral("loginPanel"));
    content->setMaximumSize(1040, 612);
    content->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    content->setMinimumHeight(510);
    auto *contentLayout = new QHBoxLayout(content);
    contentLayout->setContentsMargins(9, 9, 9, 9);
    auto *intro = new FolioLandscape(true);
    intro->setMinimumWidth(300);
    auto *introLayout = new QVBoxLayout(intro);
    introLayout->setContentsMargins(38, 50, 20, 28);
    introLayout->addWidget(makeLabel(QStringLiteral("LIBRARY    /    MANAGEMENT"), QStringLiteral("eyebrow")));
    introLayout->addSpacing(32);
    introLayout->addWidget(makeLabel(QStringLiteral("图书管理系统"), QStringLiteral("loginTitle")));
    introLayout->addWidget(makeLabel(QStringLiteral("馆藏检索    ·    借阅服务    ·    馆务管理"), QStringLiteral("loginSubtitle")));
    introLayout->addStretch();
    auto *formPanel = new QWidget;
    formPanel->setMinimumWidth(370);
    auto *formLayout = new QVBoxLayout(formPanel);
    formLayout->setContentsMargins(44, 24, 44, 24);
    formLayout->setSpacing(10);
    formLayout->addStretch();
    formLayout->addWidget(makeLabel(QStringLiteral("登录图书馆"), QStringLiteral("pageTitle")));
    formLayout->addWidget(makeLabel(QStringLiteral("使用馆员或读者账号进入系统"), QStringLiteral("mutedText")));
    formLayout->addSpacing(18);
    formLayout->addWidget(makeLabel(QStringLiteral("账号"),
                                    QStringLiteral("fieldLabel")));
    m_usernameEdit = new QLineEdit(QStringLiteral("admin"));
    m_usernameEdit->setPlaceholderText(QStringLiteral("请输入账号"));
    formLayout->addWidget(m_usernameEdit);
    formLayout->addWidget(makeLabel(QStringLiteral("密码"),
                                    QStringLiteral("fieldLabel")));
    m_passwordEdit = new QLineEdit(QStringLiteral("admin123"));
    m_passwordEdit->setEchoMode(QLineEdit::Password);
    m_passwordEdit->setPlaceholderText(QStringLiteral("请输入密码"));
    auto *passwordRow = new QHBoxLayout;
    passwordRow->addWidget(m_passwordEdit, 1);
    auto *reveal = new QPushButton(QStringLiteral("显示"));
    reveal->setCheckable(true);
    reveal->setAccessibleName(QStringLiteral("显示或隐藏密码"));
    connect(reveal, &QPushButton::toggled, this, [this, reveal](bool on) {
        m_passwordEdit->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
        reveal->setText(on ? QStringLiteral("隐藏") : QStringLiteral("显示"));
    });
    connect(m_rootStack, &QStackedWidget::currentChanged, reveal, [reveal] { reveal->setChecked(false); });
    passwordRow->addWidget(reveal);
    formLayout->addLayout(passwordRow);
    m_loginError = makeLabel(QString(), QStringLiteral("errorText"));
    m_loginError->setWordWrap(true);
    formLayout->addWidget(m_loginError);
    auto *loginButton = makePrimaryButton(QStringLiteral("登录"));
    loginButton->setMinimumHeight(44);
    formLayout->addWidget(loginButton);
    formLayout->addSpacing(10);
    auto *presets = new QHBoxLayout;
    for (const auto &account : {QStringLiteral("admin"), QStringLiteral("reader")}) {
        auto *preset = new QPushButton(account == QStringLiteral("admin")
            ? QStringLiteral("管理员演示") : QStringLiteral("读者演示"));
        preset->setObjectName(QStringLiteral("preset"));
        presets->addWidget(preset);
        connect(preset, &QPushButton::clicked, this, [this, account] {
            m_usernameEdit->setText(account);
            m_passwordEdit->setText(account + QStringLiteral("123"));
            m_loginError->clear();
            m_passwordEdit->setFocus();
        });
    }
    formLayout->addLayout(presets);
    formLayout->addStretch();
    connect(m_usernameEdit, &QLineEdit::returnPressed, m_passwordEdit, [this] { m_passwordEdit->setFocus(); });
    connect(loginButton, &QPushButton::clicked, this, &MainWindow::handleLogin);
    connect(m_passwordEdit, &QLineEdit::returnPressed,
            this, &MainWindow::handleLogin);

    contentLayout->addWidget(formPanel, 10);
    contentLayout->addWidget(intro, 11);
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    row->addWidget(content, 1000);
    row->addStretch(1);
    outer->addLayout(row);
    return makeScrollablePage(page);
}

QWidget *MainWindow::buildShellPage()
{
    auto *shell = new PageShell(QStringLiteral("馆务工作台"));
    m_navigation = shell->navigation;
    m_pages = shell->pages;
    m_userLabel = shell->identity;

    const struct {
        QString title;
        QString icon;
        QWidget *(MainWindow::*build)();
    } pages[] = {
        {QStringLiteral("工作台"), QStringLiteral(":/icons/nav-dashboard.svg"), &MainWindow::buildDashboardPage},
        {QStringLiteral("图书与库存"), QStringLiteral(":/icons/nav-books.svg"), &MainWindow::buildBooksPage},
        {QStringLiteral("馆藏维护"), QStringLiteral(":/icons/nav-catalog-tools.svg"), &MainWindow::buildCatalogToolsPage},
        {QStringLiteral("借阅与逾期记录"), QStringLiteral(":/icons/nav-loan-queries.svg"), &MainWindow::buildLoanQueriesPage},
        {QStringLiteral("借还管理"), QStringLiteral(":/icons/nav-circulation.svg"), &MainWindow::buildCirculationPage},
        {QStringLiteral("读者管理"), QStringLiteral(":/icons/nav-readers.svg"), &MainWindow::buildReadersPage},
        {QStringLiteral("统计报表"), QStringLiteral(":/icons/nav-reports.svg"), &MainWindow::buildStatisticsPage},
        {QStringLiteral("预约管理"), QStringLiteral(":/icons/nav-reservations.svg"), &MainWindow::buildReservationsPage},
    };
    for (const auto &page : pages)
        shell->addPage(page.title, page.icon, (this->*page.build)());
    if (m_session.isAdmin())
        shell->addPage(QStringLiteral("系统管理"), QStringLiteral(":/icons/nav-system.svg"), buildSystemPage());

    connect(m_navigation, &QListWidget::currentRowChanged, this, [this](int index) {
        if (!m_pages || index < 0 || index >= m_pages->count()) {
            return;
        }
        const QString pageName = m_navigation->item(index)->text();
        if (pageName == QStringLiteral("馆藏维护")) m_loadCatalogTools();
        if (pageName == QStringLiteral("借阅与逾期记录")) m_loadLoanQueries();
        if (pageName == QStringLiteral("系统管理")) refreshSystemPage();
        if (pageName == QStringLiteral("预约管理")) refreshReservations();
        if (QWidget *target = m_pages->currentWidget()) {
            auto *effect = new QGraphicsOpacityEffect(target);
            target->setGraphicsEffect(effect);
            auto *anim = new QPropertyAnimation(effect, "opacity", target);
            anim->setDuration(220);
            anim->setStartValue(0.0);
            anim->setEndValue(1.0);
            anim->setEasingCurve(QEasingCurve::OutCubic);
            connect(anim, &QPropertyAnimation::finished, target, [target] {
                target->setGraphicsEffect(nullptr);
            });
            anim->start(QAbstractAnimation::DeleteWhenStopped);
        }
    });
    connect(shell->logout, &QPushButton::clicked, this, &MainWindow::handleLogout);
    m_navigation->setCurrentRow(0);
    return shell;
}

void MainWindow::handleLogin()
{
    m_loginError->clear();
    const lib::Result result = m_authService.login(
        m_usernameEdit->text(), m_passwordEdit->text());
    if (!result.ok()) {
        m_loginError->setText(result.message);
        m_passwordEdit->selectAll();
        m_passwordEdit->setFocus();
        return;
    }

    const QString roleName = result.data.value(
        QStringLiteral("role")).toString();
    const lib::Role role = roleName == QStringLiteral("admin")
        ? lib::Role::Admin
        : (roleName == QStringLiteral("librarian")
               ? lib::Role::Librarian
               : lib::Role::Reader);
    const lib::OperatorContext context{
        result.data.value(QStringLiteral("user_id")).toLongLong(),
        result.data.value(QStringLiteral("user_name")).toString(),
        role,
        result.data.value(QStringLiteral("authenticated")).toBool(),
        result.data.value(QStringLiteral("session_generation")).toLongLong()};

    if (context.role == lib::Role::Reader) {
        lib::PersonalService service(Database::connection());
        const lib::Result overview = service.getOwnOverview(context);
        if (!overview.ok()) {
            m_loginError->setText(overview.message);
            m_passwordEdit->selectAll();
            m_passwordEdit->setFocus();
            return;
        }
        m_session = UserSession::fromOperatorContext(context);
        m_session.displayName = result.data.value(QStringLiteral("display_name")).toString();
        m_readerPortal = buildReaderPortal(overview.data);
        m_rootStack->addWidget(m_readerPortal);
        m_rootStack->setCurrentWidget(m_readerPortal);
        m_passwordEdit->clear();
        showStatus(QStringLiteral("登录成功"), true);
        return;
    }

    m_session = UserSession::fromOperatorContext(context);
    m_session.displayName = result.data.value(
        QStringLiteral("display_name")).toString();
    if (!m_staffShell) {
        m_staffShell = buildShellPage();
        m_rootStack->addWidget(m_staffShell);
    }
    m_userLabel->setText(QStringLiteral("%1  ·  %2")
                             .arg(m_session.displayName,
                                  m_session.isAdmin() ? QStringLiteral("管理员")
                                                      : QStringLiteral("馆员")));
    m_rootStack->setCurrentWidget(m_staffShell);
    m_navigation->setCurrentRow(0);
    m_passwordEdit->clear();
    processExpiredReservations();
    refreshAll();
    showStatus(QStringLiteral("登录成功，欢迎进入馆务工作台"), true);
}

void MainWindow::handleLogout()
{
    lib::OperatorContext context = operatorContext();
    m_authService.logout(context);
    m_session.clear();
    m_usernameEdit->setText(QStringLiteral("admin"));
    m_passwordEdit->setText(QStringLiteral("admin123"));
    m_loginError->clear();
    m_rootStack->setCurrentIndex(0);
    if (m_staffShell) {
        m_rootStack->removeWidget(m_staffShell);
        m_staffShell->deleteLater();
        m_staffShell = nullptr;
        m_loadCatalogTools = {};
        m_loadLoanQueries = {};
        m_loadReservations = {};
        m_loadSystemTable = {};
    }
    if (m_readerPortal) {
        m_rootStack->removeWidget(m_readerPortal);
        m_readerPortal->deleteLater();
        m_readerPortal = nullptr;
    }
    m_usernameEdit->setFocus();
}

bool MainWindow::checkPermission(Permission permission)
{
    const lib::Result result = PermissionService::requirePermission(
        operatorContext(), permission);
    if (result.ok()) {
        return true;
    }
    showStatus(result.message, false);
    return false;
}

void MainWindow::refreshAll()
{
    refreshDashboard();
    refreshBooks();
    refreshCopies();
    refreshCirculation();
    refreshReaders();
    refreshStatistics();
    refreshReservations();
}

void MainWindow::showStatus(const QString &message, bool success)
{
    statusBar()->setProperty("success", success);
    statusBar()->style()->unpolish(statusBar());
    statusBar()->style()->polish(statusBar());
    m_statusLabel->setText(message);
    m_statusLabel->setToolTip(message.toHtmlEscaped());
    if (m_toast && m_rootStack
        && (m_rootStack->currentWidget() == m_staffShell || m_rootStack->currentWidget() == m_readerPortal)) {
        m_toast->showMessage(message, success);
    }
}
