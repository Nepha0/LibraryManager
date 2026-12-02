#pragma once

#include "../library-backend-b/src/auth/authservice.h"
#include "../books/bookservice.h"
#include "../circulation/circulationservice.h"
#include "../library-backend-b/src/readers/readerservice.h"
#include "../statistics/statisticsservice.h"
#include "../library-backend-c/src/contract_c.h"

#include <QMainWindow>
#include <QVariantMap>
#include <functional>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class QWidget;
namespace WindowWidgets {
class ToastNotification;
class DashboardChartWidget;
class PageShell;
}

class MainWindow : public QMainWindow
{
public:
    explicit MainWindow(QWidget *parent = nullptr);
    bool openDemoSession();
    bool checkReaderDemoSession();

private:
    QWidget *buildLoginPage();
    QWidget *buildShellPage();
    WindowWidgets::PageShell *buildReaderPortal(const QVariantMap &overview);
    void refreshReaderPortal();
    QWidget *buildDashboardPage();
    QWidget *buildBooksPage();
    QWidget *buildCirculationPage();
    QWidget *buildReservationsPage();
    QWidget *buildReadersPage();
    QWidget *buildStatisticsPage();
    QWidget *buildCatalogToolsPage();
    QWidget *buildSystemPage();
    QWidget *buildLoanQueriesPage();
    void showBookDetails(qint64 bookId);
    void editCatalogBook(qint64 bookId = 0);
    void refreshSystemPage();

    void handleLogin();
    void handleLogout();
    void addBook();
    void addReader();
    void updateSelectedReader();
    void toggleSelectedReaderStatus();
    void showSelectedReaderDetail();
    void openReaderDetails();
    void clearReaderSelection();
    QString borrowBarcode() const;
    void borrowBook();
    void locateReturnLoan();
    void confirmReturnLoan(qint64 loanId);
    void returnSelectedBook();
    void renewSelectedLoan();
    void reserveSelectedBook(qint64 bookId);
    void exportLoans();
    void refreshAll();
    void refreshDashboard();
    bool selectStaffPage(const QString &name);
    void refreshBooks();
    void refreshCopies();
    void refreshCirculation();
    void refreshReservations();
    void processExpiredReservations();
    void refreshReaders();
    void refreshStatistics();
    void showStatus(const QString &message, bool success);
    bool checkPermission(Permission permission);
    void finishCirculationAction(const lib::Result &result);
    lib::OperatorContext operatorContext() const;
    int findReaderId(const QString &readerNo, QString *error) const;

    AuthService m_authService;
    BookService m_bookService;
    ReaderService m_readerService;
    CirculationService m_circulationService;
    StatisticsService m_statisticsService;
    UserSession m_session;

    QStackedWidget *m_rootStack = nullptr;
    QWidget *m_staffShell = nullptr;
    std::function<void()> m_loadCatalogTools;
    std::function<void()> m_loadLoanQueries;
    std::function<void()> m_loadSystemTable;
    WindowWidgets::PageShell *m_readerPortal = nullptr;
    QListWidget *m_navigation = nullptr;
    QStackedWidget *m_pages = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_userLabel = nullptr;
    QLineEdit *m_usernameEdit = nullptr;
    QLineEdit *m_passwordEdit = nullptr;
    QLabel *m_loginError = nullptr;

    QLabel *m_titlesStat = nullptr;
    QLabel *m_availableStat = nullptr;
    QLabel *m_activeLoansStat = nullptr;
    QLabel *m_overdueStat = nullptr;
    QLabel *m_dueTodayStat = nullptr;
    QLabel *m_pendingReservationsStat = nullptr;
    QTableWidget *m_dashboardLoans = nullptr;

    QLineEdit *m_bookSearch = nullptr;
    QLineEdit *m_bookTitle = nullptr;
    QLineEdit *m_bookAuthor = nullptr;
    QLineEdit *m_bookIsbn = nullptr;
    QComboBox *m_bookCategory = nullptr;
    QSpinBox *m_bookCopyCount = nullptr;
    QTableWidget *m_booksTable = nullptr;
    QComboBox *m_catalogCategoryFilter = nullptr;
    QComboBox *m_catalogStatusFilter = nullptr;
    QLineEdit *m_catalogPublisherFilter = nullptr;
    QLabel *m_catalogPageLabel = nullptr;
    QPushButton *m_catalogPrevious = nullptr;
    QPushButton *m_catalogNext = nullptr;
    int m_catalogPage = 1;

    QLineEdit *m_borrowReaderNo = nullptr;
    QComboBox *m_borrowCopy = nullptr;
    QTableWidget *m_activeLoansTable = nullptr;
    std::function<void()> m_loadReservations;

    QLineEdit *m_readerNo = nullptr;
    QLineEdit *m_readerName = nullptr;
    QLineEdit *m_readerPhone = nullptr;
    QTableWidget *m_readersTable = nullptr;
    QLineEdit *m_readerFilterNo = nullptr;
    QLineEdit *m_readerFilterName = nullptr;
    QComboBox *m_readerFilterStatus = nullptr;
    QLabel *m_readerDetail = nullptr;
    QLabel *m_readerPageLabel = nullptr;
    QPushButton *m_readerPreviousPage = nullptr;
    QPushButton *m_readerNextPage = nullptr;
    QVariantMap m_appliedReaderFilter;
    int m_readerPage = 1;
    int m_selectedReaderId = 0;
    bool m_selectedReaderEnabled = true;

    QLabel *m_reportTitles = nullptr;
    QLabel *m_reportReaders = nullptr;
    QLabel *m_reportLoans = nullptr;
    WindowWidgets::ToastNotification *m_toast = nullptr;
    WindowWidgets::DashboardChartWidget *m_dashboardChart = nullptr;
    QLabel *m_reportOverdue = nullptr;
    QTableWidget *m_historyTable = nullptr;
};
