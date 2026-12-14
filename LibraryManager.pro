QT += core gui widgets sql svg core-private gui-private
CONFIG += c++17
TEMPLATE = app
TARGET = LibraryManager
INCLUDEPATH += $$PWD
INCLUDEPATH += $$PWD/library-backend-a/src
# 后端C服务的头文件以 "services/..." 方式互相包含（PR #12 引入），
# 独立构建时由 library-backend-c/src/src.pro 提供该路径，应用总工程需同步补齐。
INCLUDEPATH += $$PWD/library-backend-c/src
include(library-backend-b/backend-b.pri)
INCLUDEPATH += $$PWD/library-backend-a/third_party/QXlsx
SOURCES += $$files($$PWD/library-backend-a/third_party/QXlsx/*.cpp)
HEADERS += $$files($$PWD/library-backend-a/third_party/QXlsx/*.h)
SOURCES += app/main.cpp \
           app/mainwindow.cpp \
           app/mainwindow_books.cpp \
           app/mainwindow_readers.cpp \
           app/mainwindow_reader_portal.cpp \
           app/mainwindow_circulation.cpp \
           app/mainwindow_reservations.cpp \
           app/mainwindow_reports.cpp \
           app/windowwidgets.cpp \
           app/mainwindow_catalog_tools.cpp \
           app/mainwindow_system.cpp \
           app/mainwindow_loan_queries.cpp \
           app/catalogsearch.cpp \
           library-backend-a/src/services/AdvancedSearchService.cpp \
           library-backend-a/src/services/CategoryService.cpp \
           library-backend-a/src/services/ImportExportService.cpp \
           library-backend-c/src/services/OverdueService.cpp \
           tests/service_smoke_test.cpp \
           library-backend-a/src/services/BookService.cpp \
           library-backend-a/src/services/SearchService.cpp \
           library-backend-a/src/services/CopyService.cpp \
           library-backend-a/src/database/DatabaseManager.cpp \
           library-backend-c/src/services/BorrowService.cpp \
           library-backend-c/src/services/ReturnService.cpp \
           library-backend-c/src/services/RenewService.cpp \
           library-backend-c/src/services/PersonalService.cpp \
           library-backend-c/src/services/RecommendService.cpp \
           library-backend-c/src/services/ReservationService.cpp \
           common/database.cpp \
           books/demobookservice.cpp \
           circulation/circulationservice.cpp \
           statistics/statisticsservice.cpp
HEADERS += app/folio.h \
           app/mainwindow.h \
           app/windowwidgets.h \
           tests/service_smoke_test.h \
           app/backendintegration.h \
           common/contract.h \
           common/database.h \
           books/bookservice.h \
           circulation/circulationservice.h \
           statistics/statisticsservice.h
RESOURCES += resources/resources.qrc
RC_FILE = resources/app.rc
