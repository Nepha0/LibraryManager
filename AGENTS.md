# LibraryManager 项目经验规则

（2026-12-10 建立，后续做相关任务前先读本文件，避免重复踩坑）

## 1. 角色权限必须查源码，不许凭记忆

- 权威来源：`library-backend-b/src/auth/permissionservice.cpp` 的 `permissionsForRole()`（第 20–57 行）。每次回答角色权限前先读该函数。
- 当前事实：admin 9 项（含 ManageUsers / ManageParams / ViewOperationLogs）；librarian 5 项（ViewBooks / ManageBooks / ViewReaders / ManageReaders / ManageCirculation，无 ManageUsers）；reader 2 项（ViewBooks / ViewPersonalCenter）。
- 曾犯错误：凭记忆说 reader "仅 ViewPersonalCenter"，漏了 ViewBooks。用户明确要求"不可以自己乱编"，故立此条。

## 2. 读者登录的两道关卡

- 第一道：`AuthService::login()` 查 `users` 表的账号密码与 active。
- 第二道：`app/mainwindow.cpp` 的 `handleLogin()` 对 reader 角色额外调用 `PersonalService::getOwnOverview()`，校验 `readers WHERE user_id = ? AND active = 1`。
- 因此"账号或密码错误"≠"账号未关联可用的读者档案"，两者根因完全不同，先查库再下结论。
- 用"系统管理 → 新增账号"建的 reader 账号不会自动建档案，必然卡在第二道关卡。这是流程缺口，不是密码问题。

## 3. 演示读者账号 reader / reader123

- 它不是建表自带，由 `database/seeds/demo_reader.sql` 创建。
- 缺失时用 `scripts/init-mysql.ps1 -DemoReaderOnly` 恢复；脚本幂等，只新增账号并关联 R001，不动其他数据。
- seed 条件严格：R001 存在、姓名"演示读者"、active=1、user_id IS NULL、users 表无 reader 账号。
- 测试读者功能用此账号。

## 4. 绑定账号与档案的入口（可发现性极差）

- 入口不在"系统管理"页，也不在读者管理主页面的按钮栏。
- 路径：读者管理 → 选中读者 → "查看读者详情"按钮 → 详情弹窗内"绑定读者账号"按钮（`app/mainwindow_readers.cpp` 第 599 行）。
- 显示条件：该读者尚未绑定账号（username 为空）且当前账号有 ManageUsers 权限（只有 admin）。已绑定的读者看不到该按钮，属正常。

## 5. 本机数据库查询方式（已验证可用）

- MySQL 8.4.10，ODBC DSN `library_data` → `library_manager` 库，用户 root；密码在 HKLM `SOFTWARE\ODBC\ODBC.INI\library_data` 的 PWD 值。
- Python 未装 pymysql/pyodbc；用 `C:\Program Files\MySQL\MySQL Server 8.4\bin\mysql.exe`，密码经 winreg 读入 `MYSQL_PWD` 环境变量传入（勿回显明文）。
- PowerShell 工具 stdout 不可靠；Bash 里调 powershell.exe 会被安全策略拦截。

## 6. 与用户讨论设计问题时的态度

- 用户要求：不急着肯定，要提出不同意见。给事实、给源码证据、给权衡，不附和情绪、也不回避问题。

## 7. 测试数据脚本的 undo 段（表述要精确）

- 曾犯错误：把 undo 段说得像 Ctrl+Z 自动生效。实际它是**人工手动执行的反向 SQL**，不是自动回滚。
- 简单反写救不了被 DELETE 的记录——记录内容已丢。要真正可恢复，必须**先备份**：`CREATE TABLE xxx_backup AS SELECT ...`，undo 时从备份 INSERT 回去。
- `loans.active_copy_id` 是 STORED 生成列，undo 的 INSERT 必须列出具体列名，**不能带上 active_copy_id**，否则报错。
- undo 段针对的是所有可逆修改（删记录 + 改副本状态），不只是库存显示。
- 教训：说"附带 undo 段"时必须同时说清"需手动执行 + 需备份表 + 生成列不能插"，否则是误导。

## 8. 账号与档案的关系、两种"停用"的不对称（勿再讲错）

- 概念：借书证号就是 `readers.reader_no`，**借书证 = 读者档案，是同一个东西**，不是两样东西。分开的是"登录凭证 users"与"业务档案 readers"。
- 基数：`readers.user_id` 是 `UNIQUE KEY uk_readers_user_id` 且可空 → **双向 1:1（可选）**。一个账号最多绑一个档案，一个档案最多绑一个账号；不能"一个账号多个借书证"。`user_id=NULL` 可重复，故临时读者可有多个无账号档案。
- 临时读者能借书的依据：`readerservice.cpp:258` 用 `COALESCE(u.active, 1)` —— 没有账号时默认视为账号启用，所以无账号档案照样能借。
- **只停用账号**（users.active=0）：登录第一关拒（`authservice.cpp:90-95`"账号已停用"）；已登录会话被 generation 失效（`userservice.cpp:1126-1129`）；借新书被拒（`readerservice.cpp:283-285`"关联账号已停用"）；还书不受影响（`circulationservice.cpp:235-257` 不校验资格）；无前置检查，随时可停。
- **只停用档案**（readers.active=0）：登录第一关过、第二关拒（`PersonalService.cpp:18-23`"账号未关联可用的读者档案"）；借新书被拒（`"读者已停用"`）；**不能踢已登录会话**（`readerservice.cpp:701-714` 未调 `invalidateUserSessions`）；**有未归还图书时直接拒绝停用**（`readerservice.cpp:676-699`）。
- 对称点：两种停用都不删借阅流水，历史与推荐热度（全库 loans 聚合）都保留。

## 9. 系统定位（理解一切设计的地基）

- 这是 **Qt Widgets 桌面程序**（`build/Desktop_Qt_6_12_0_MinGW_64_bit_Debug`），不是网站/小程序；通过 ODBC DSN `library_data` 直连 MySQL。没有 Web 服务端，读者无法"用手机登录"，只能在装了客户端并配好 ODBC 的电脑上登录。
- 核心场景是**馆员在图书馆前台用这台电脑辅助办业务**：借还、馆藏、读者管理都在馆员侧。读者门户是附加的查询 + 有限自助窗口。
- **纠错（曾犯）**：说读者门户"全是只读、无写操作"是错的。实际有 3 个写操作：提交预约（`mainwindow_reader_portal.cpp:239,305-307` → `mainwindow_reservations.cpp:89-122`）、取消预约（同上文件 `:195-212`）、续借（`:160-179`）。查功能前先看按钮的 connect 槽，不要凭"门户"二字推断只读。
- 读者端不能借书/还书：借还入口只在 `mainwindow_circulation.cpp`，需 `ManageCirculation` 权限，reader 角色无此权限。预约有前置条件：有可借副本时不允许预约（`ReservationService.cpp:97`，错误码 3006）。
- "自助借还"缺的不是扫码硬件，而是带身份校验的自助终端权限模型；给 reader 加按钮会被权限层拦下。
- 因此"借书只能由馆员写"是设计前提，账号不是读者的完整身份，只是查询凭证。脱离这个场景抽象谈"账号 vs 档案"必然混乱。

## 10. 项目定位（文档原文，勿再凭代码猜）

- 权威出处：`README.md`、`docs/DEMO.md`、`docs/ROADMAP.md`、`docs/TEAM.md`、`docs/ARCHITECTURE.md`。
- 定位：**四人课程项目的单进程 Qt 桌面馆务工作台（课程演示版）**，附带读者只读门户。不是网站、不是面向读者的线上服务平台。
- 原文证据：`README.md:3`"四人课程项目……课程演示版"；`README.md:55`"当前界面提供馆务工作台……尚未接入管理界面"；`TEAM.md:15`"单进程 Qt 桌面应用"；`ROADMAP.md:9`"网络和手机端作为后续选项，先完成桌面核心业务"；`DEMO.md:5`"确认 Qt、MySQL 和四个模块接口能够形成完整闭环。它不是最终成品"；`DEMO.md:30`"管理员与馆员可以新增馆藏、登记读者和办理借还"。
- 为何如此：4 人 4 周的教学项目，目标是验证四模块技术闭环 + 演示权限分层（`ARCHITECTURE.md:31`"权限检查必须在业务入口执行"），不是产品化。借还权限收在馆员侧是为了保证"借阅记录与实体书状态一致"（`ARCHITECTURE.md:22`）。
- 用户迷惑的根源：`README.md:9-14` 把 reader 演示账号与 admin 并列，易误以为读者端是对等完整产品；实际主体是馆务工作台。讨论定位时先引文档原文，再谈代码。

## 11. 推荐算法测试造数脚本（已验证可用）

- 脚本：`scripts/seed_recommendation_loans.sql`，日期用 `DATE_SUB(CURDATE(), INTERVAL n DAY)` 相对计算，保证任何时间运行都落在近 90 天窗口内。
- 实现要点：用**存储过程 + EXIT HANDLER** 保证原子性（纯 START TRANSACTION + 裸语句在 mysql 客户端遇错会继续执行，造成半截数据）；读者行/副本行 `FOR UPDATE`；校验读者资格、副本可借、同一副本无重复在借、借阅上限；在借才改副本为 borrowed；写 operation_logs（detail 带 `[SEED]`）；INSERT 不含生成列 active_copy_id；前置检查 loans 非空即拒绝。
- 造数结构：R001 已归还文学×2+计算机×2+NULL类×1（喂个人偏好）、在借1笔逾期（喂副本状态）；R002 已归还3笔（喂全库热门）。验证结果：推荐返回 6 条有信号书。
- UNDO 段必须人工执行：恢复副本状态 + 删 `[SEED]` 日志 + 删 `id > 备份表MAX(id)` 的 loans。已在临时库 seed_test 验证过执行与回滚，生产库未被触碰。
- 手工借还测试清单：`docs/MANUAL_BORROW_TEST_CASES.md`（8 条轻量用例）。
- **2026-12-10 已执行**：脚本已跑进生产库 `library_manager`（9 笔 loans / 9 条日志，执行前 loans=0）；推荐算法 `RecommendService.cpp` 第 46 行硬过滤已删除，仅保留 `status='active' + available_count>0 + NOT EXISTS(已借)`；已增量编译 Debug exe（22:12），SQL 验证推荐返回 8 条（6 有信号 + 2 兜底）。如需撤销数据，跑脚本末尾 UNDO 段；撤销代码则把第 46 行过滤条件加回并重编译。
- 重新编译流程：程序运行时 exe 被 Windows 锁定会链接失败，须先 taskkill；然后 `cd build/Desktop_Qt_6_12_0_MinGW_64_bit_Debug && mingw32-make.exe -f Makefile.Debug -j4`（Qt 6.12.0/mingw_64 + MinGW 1310_64 在 PATH）。

## 12. 预约的馆务端处理流程（读者提交后）

- 读者提交预约：`ReservationService::reserve()`（`library-backend-c/.../ReservationService.cpp:52`）→ 状态 `waiting`，排队号=max+1，受 `uk_active_reservation` 唯一约束（同书同读者只能一条 active）。
- 前置硬条件：该书**无任何 available 副本**才允许预约（`:94-97`，错误码 3006），有库存时读者端看不到可预约或提交被拒。
- 馆务端页面「图书预约」（`mainwindow_reservations.cpp:14`）：列=书名/读者编号/读者/排队号/状态/申请时间/取书截止时间；状态下拉=全部/排队中 waiting/待取 ready_to_pick/已完成 finished/已取消 cancelled/已失效 expired；可按图书编号看队列。
- 两个按钮（均需 ManageCirculation）：①「办理取书」→ 扫条码走 `BorrowService::borrow(...,expectedReservationId)`，副本 reserved→borrowed 且预约 ready_to_pick→finished；②「取消所选预约」`cancelReservation()`（`:148`）→ waiting 直接取消，ready_to_pick 先释放副本 reserved→available 再取消。
- **已删除「处理队首」按钮（2026-12-13）**：原 `promoteNext()` 手动入口与 `ReturnService::returnBook()` 第 74-113 行的还书自动流转重复——预约只在无 available 副本时可提交，还书瞬间自动把队首转 ready_to_pick、副本转 reserved，因此手动按钮要么无 available 副本（报"无可借副本"）、要么 waiting 已被自动消费（报"无排队中预约"），正常闭环里永远不可用。经用户确认直接删掉前端按钮（`app/mainwindow_reservations.cpp` 删创建/启用/点击响应块，12:29 增量编译通过）。**后端 `promoteNext()` 必须保留**：`processExpiredPickups()` 超时处理（`:236`）依赖它推进下一队首，仅去掉前端入口。教训：功能若因设计重复导致入口长期不可用，应删入口而非置灰保留。
- 超时：`processExpiredPickups()`（`:216`）由界面在刷新时调用（需手动触发路径），把过期 ready_to_pick 转 expired 并释放副本，再推进下一队首。续借时若该书有其他读者 waiting/ready_to_pick 预约会被拒（`RenewService.cpp`）。

## 13. 借还测试结果与用例设计教训（2026-12-11）

- `docs/MANUAL_BORROW_TEST_CASES.md` 已改造为**测试执行报告**（答辩展示用）：8 条中 7 条通过，用例 8 差异判定非缺陷。
- **停用读者档案的硬规则**：`readerservice.cpp:676-699` 的 `setActive(false)` 先查 `loans WHERE reader_id=? AND returned_at IS NULL`，>0 则 rollback + 报"读者有未归还图书，不能停用"。所以"借出后停用该读者"在界面上做不到，用例 8 原前置条件（停用后再归还）与规则冲突，实测卡在停用步。
- **判定原则**：用例结果与预期不符时，先读业务规则源码判断"是实现错还是用例前置错"，不要直接判 bug。此例系统行为正确。
- **还书不校验读者资格**（`circulationservice.cpp:235-257`）由此在正常前端流程下不可达（无法构造"已停用+有未还"状态）。若要测该分支，需 DB 侧直改 readers.active=0 绕过前端停用校验，再走还书。
- 写测试用例前先核对**当前库真实状态**：写清单时 loans 为空，实际推荐脚本已造 9 条（R001 6/R002 3），在借数与上限判断会偏移；barcode 的 status 也要查（如 DEMO-CATALOG-005-C01 是 maintenance，不可借）。教训：清单的"使用前提"必须与实际库一致，或修改前先核库。

## 14. 图书导入新增「数量」列（2026-12-11 改功能）

- 改动文件：`library-backend-a/src/services/ImportExportService.{h,cpp}` 的**图书导入**路径（CSV + XLSX 共用 helper）。副本导入、导出、数据库结构均未动。
- 行为规则：`数量` 留空/0 → 只导书目；=N（0-1000 整数）→ 导书目 + 自动生成 N 条副本；`ISBN` 已存在 → 不重建书目，从已有最大序号往后追加副本（补货）；已下架图书拒绝追加；生成副本 `acquired_date=CURDATE()`、`location=''`、`status='available'`。
- 实现要点：新增 `upsertBookAndCopies()` 私有成员函数，CSV/XLSX 两条路径共用，避免行为分叉；续号用**解析 `{ISBN}-C` 后缀取 max**（不用 SQL LIKE，避开 `_`/`%` 通配符），再加一次条码查重双保险；新增 `parseQuantity()` 容忍 xlsx 数值单元格的 `"3.0"`；取新增 bookId 用 `SELECT LAST_INSERT_ID()`（与 `books/demobookservice.cpp:68` 同口径，ODBC 下比 `lastInsertId()` 稳）。
- **重要教训（用户纠正）**：自动生成的副本没有 CSV 日期列可填，入藏日期必须取导入当天 CURDATE()，不能机械照搬旧副本导入路径的"留空"默认。规则差异来自"信息来源不同"，不是随意选择。
- 概念澄清：`新增馆藏`（`app/mainwindow_books.cpp`，单条录入带复本数 SpinBox → `books/demobookservice.cpp:addBook()` 已能自动生成 `{ISBN}-C01..N` 条码）与 `批量导入`（馆藏工具页 CSV/XLSX）是**两条独立路径**，此前我混淆过。用户说的"填数量自动生成"在单条路径早就有，本次是把它补到批量导入路径。
- CSV 交付：`docs/catalog_import_books.csv`（25 条书目带数量，共 61 册，10 个现有分类，UTF-8 BOM）；`docs/catalog_import_copies.csv`（3 行极小清单，覆盖副本导入入口，条码 `DEMO-CATALOG-111-X01..X03` 避开已有 `-C` 序列）。
- 验证方式：临时库克隆 + Python 按同等逻辑预演（25 条 / 61 册 / 日期 CURDATE() / 续号 C13-C15 正确），生产库未触碰；增量编译 24s 通过。真实导入由用户在前端操作后查库核对。

## 15. 真实 ISBN 与图书馆条码必须分开（2026-12-11 概念纠正）

- **曾犯错误**：上一版 `catalog_import_books.csv` 用 `BULK-2026-XXXX` 当 ISBN。用户明确指出这是把 ISBN 与图书馆自编条码搞混了。ISBN 必须是**真实出版物自带的书号**，不能编造；图书馆自编的馆藏号是条码，两者不是一回事。
- **两层模型（用户拍板口径）**：以不同 ISBN 区分不同书目（`books` 表），以不同条码区分同一书的不同副本（`book_copies` 表）。一种书可有多本实体，同 ISBN 不同条码。
- **"不可重复"的正确落点**：数据库里 `books.isbn` 唯一（书目层）、`book_copies.copy_code` 唯一（副本层）两层都保留，各管各的。业务层借还按条码（copy_code）定位副本，这一层本来就对。不要再提议去掉 ISBN 的唯一约束——用户要的是"ISBN 真实 + 条码独立"，不是取消 ISBN 唯一。
- **新版 CSV 交付（2026-12-11）**：联网检索 15 本真实出版物，ISBN 经图书馆 OPAC / 出版社官方来源逐一核实。`docs/catalog_import_books.csv` 表头 `ISBN,书名,作者,出版社,出版日期,分类,简介`（**去掉了"数量"列**——避免触发 `{ISBN}-C01` 自动条码再次把条码绑到 ISBN 上）；`docs/catalog_import_copies.csv` 用图书馆独立编号 `LIB2026-0001..0034`（与 ISBN 无任何派生关系），通过 ISBN 列关联书目，共 34 册。均为 UTF-8 BOM。
- **导入顺序**：必须先导书目 CSV（建 books），再导副本 CSV 建副本；副本 CSV 要求 ISBN 对应书目已存在（`ImportExportService.cpp:384`），反序会报"对应图书不存在"。
- 教训：造演示数据时也要分清"书号（ISBN，真实且全局唯一）"与"馆藏条码（本馆自编、可任意规则）"，不要用自编串冒充 ISBN。
- 带数量版本（2026-12-11 用户要求）：`docs/catalog_import_books_with_qty.csv`，在真实 15 本基础上加可选"数量"列（34 册分布 2~3）。**导入该版会触发自动生成 `{真实ISBN}-Cxx` 条码**，故不要再与独立条码版副本 CSV 同时导入（否则重复建馆）。前端书籍详情页本就把真实 ISBN 显示在书目信息栏、条码单独列在"馆藏副本"表格（`mainwindow_catalog_tools.cpp:44` / `:59`），无需改前端。

## 16. 修复 nowExpr 方言 bug（2026-12-11 改 bug）

- **现象**：用户测试「下架图书」报"下架图书失败"，「编辑副本补馆藏位置」报 ODBC "函数序列错误"(HY010)。
- **根因**：`BookService::shelveOff()` / `updateBook()`、`CopyService::updateCopy()` / `changeCopyStatus()` 用了 `DatabaseManager::instance().nowExpr()`（无参成员版），靠 A 板块单例自己的 `m_db` 判断驱动；但 app 走 `common/database.cpp` 的另一套 QODBC 连接，全项目只有 demo/测试初始化过该单例，app 启动时它是空的 → driverName 为空 → nowExpr 返回 SQLite 方言 `datetime('now','localtime')`，MySQL 8.4 报 1064 / ODBC 报 HY010。实测生产库 8 本有借阅记录的书全是 active、updated_at 停在造数时间，证明 UPDATE 从未成功。
- **修复**：四处调用统一改为静态版 `DatabaseManager::nowExpr(m_db)`（传各 service 已连好的 QODBC 连接，必返回 `NOW()`）。另修 `updateCopy()`：acquired_date 留空由 `''` 改为绑定 NULL（MySQL STRICT 模式写空串报 1292）；`shelveOff()`/`updateCopy()` 的 `prepare()` 补返回值检查并透出真实 SQL 错误文案。
- **验证**：2026-12-11 17:32 增量编译 Debug exe 通过（先 taskkill 关闭运行中的 exe）；生产库未因本次验证被改动（SQL 预演全部在事务内回滚）。真实前端下架/改副本由用户操作后查库确认。
- **仍未做（待用户定）**：①"恢复上架"功能——全项目无 unshelve 入口，但 DDL 拍板文档第 210/219 行写"下架书可重录/可恢复上架"，文档与代码不符；②本次只改 4 处 nowExpr + 1 处日期 NULL，其它 service 若有同类调用需另查（已 grep 确认全项目仅此 4 处）。
- **后续修复：空白 toast（同日）**：`Form` 保存成功用 `showStatus(form.result.message)` 弹提示，但 `updateCopy` / `changeCopyStatus` / `updateBook` 成功时 `return fetchXxxRow()` 走 `Result::success()` 默认空 message → 弹空白框。改为先接 `Result r = fetch...Row()` 再赋简短文案：`updateCopy`/`updateBook` = "已更新"，`changeCopyStatus` = "已变更"（用户要求只做状态提示、不带细节）。17:46 增量编译通过。教训：Project 里后端成功返回若前端要弹 message，必须给 `Result.message` 赋值，不能裸 `fetchXxxRow()` 直接返回。

## 17. 预约功能测试造数与验证（2026-12-11，方案甲）

- **用户决策**：预约测试用方案甲（生产库 + UNDO 段），后端脚本 + 前端手工案例都要；因两名预约者借书余量紧张，授权新建 1-2 个读者档案。
- **造数脚本**：`scripts/seed_reservation_test.sql`（已在生产库执行）。新建 R003/R004 两个**无账号临时读者**（`user_id=NULL`，`COALESCE(u.active,1)` 使其资格通过）当蓄水池，只借书不预约；书A《围城》(id=46) 副本 104/105/138/139 借给 R003、书B《百年孤独》(id=47) 副本 106/107/140/141 借给 R004，各 4 本全 borrowed → 两书无 available，满足预约前置。预约者用已有账号的 R001/R002（各在借 1 本，办理取书不撞上限）。
- **脚本纪律**：存储过程 + EXIT HANDLER + FOR UPDATE + 备份表（`readers/loans/copies/resv_bak_before_resv_seed`）+ UNDO 段；INSERT 不含生成列 `active_copy_id`/`active_rid`；日志带 `[RESV-SEED]`。新建读者放在事务内（失败随事务回滚，不留半截档案）。
- **验证**：先在临时克隆库 `resv_seed_test` 预演造数 + UNDO（UNDO 后读者回到 2、loans 回到 16、预约 0、borrowed 归 0、日志清零），通过后才动生产库。生产库执行结果与预演一致。
- **后端验证**：`scripts/verify_reservation_backend.sql`（临时库执行，每条事务后 ROLLBACK），8 条状态机断言全 PASS：有库存拒绝 / 排队号1 / 唯一约束拦截 / 多读者排队 1、2 / 处理队首(副本reserved+预约ready_to_pick+截止72h) / 办理取书(borrowed+finished) / 取消waiting不动副本 / 取消待取释放副本。注意 MySQL 不允许 INSERT 时子查询同表(ERROR 1093)，排队号要先 SET @q 再 INSERT；跑验证需 `--force`（唯一约束报错是预期）。
- **关键约束（易踩）**："办理取书"是 `BorrowService::borrow(..., expectedReservationId)`，受 `uk_active_copy` 约束，同一副本不能有两笔未归还记录——所以必须先还回、副本转 reserved、再借给预约者。2026-12-13 已删除前端"处理队首"按钮（与还书自动流转功能重复、在正常闭环永远不可用），waiting→ready_to_pick 由 `ReturnService::returnBook()`（`:74-113`）在还书时自动完成；后端 `promoteNext()` 保留供 `processExpiredPickups()` 超时处理使用。
- **测试报告**：`docs/MANUAL_RESERVATION_TEST_CASES.md`（答辩用）：8 条用例，后端 8 条 + 前端 8 条均填 ✅，预约测试闭环完成。含专项分析、数据快照、前端演示脚本、UNDO/边界说明。
- **仍未做**：超时失效 `processExpiredPickups()` 手工用例未覆盖（PR#12 的边界测试已覆盖自动路径）。

## 17. 全量业务测试（2026-12-13）
- **PR #12 合并**：仓库唯一 open PR 是 #12（backend-c 边界测试 + promoteNext 惰性释放修复 + listLoans 读者范围修复），12-11 有 4 个新提交（非停在 12.06）。用户授权后 stash → 快进合并到 `cbefd6c` → stash pop 零冲突；因 .pro 改动重跑 qmake 后全量编译通过。生产库零写入。
- **测试矩阵**（见 `docs/FULL_TEST_REPORT.md`）：主程序 smoke（独立库 `library_manager_smoke`）退出码 0；UI 冒烟退出码 0；backend-c 原 QTest + 边界套件（内存 SQLite）全过（边界 140 断言）；backend-a QTest 25/25；backend-b smoke 135 PASS / 0 FAIL。
- **运行坑（重要）**：系统 PATH 里 `miniconda3\Library\bin\Qt6Core.dll` 排在 Qt 之前，直接跑 exe 报 `0xC0000139`（入口点找不到）。**每次跑测试前必须把 `C:\Qt\6.12.0\mingw_64\bin` 置 PATH 最前**，并用 PowerShell 的 `Start-Process -Wait -PassThru` 取 GUI 程序退出码。
- **真实回归（已修）**：导入 `upsertBookAndCopies()` 取新增书目 id 曾用 `SELECT LAST_INSERT_ID()`（为 ODBC/MySQL 规避 lastInsertId 返回 0），但 SQLite 内存库无此函数致 A QTest 3 项挂。改为按驱动分支：`QODBC/QMYSQL` 走 `SELECT LAST_INSERT_ID()`，其它（SQLite）走 `QSqlQuery::lastInsertId()`。修复后往返测试全绿。
- **两项测试层失配已收尾（2026-12-13 13:18，用户确认"全绿收口"）**：① A QTest `importCsvBooksErrorRows` 旧期望 imported=3，新业务口径为"库内已有 ISBN → 复用书目、计入成功"，已把期望改为 imported=4 / error=5，并确认 `EXIST1` 不再出现在错误行；② backend-b smoke 的 `ReaderDetail.overdueLoans` 是 commit 39858cf 契约适配后的历史遗留引用，实际字段在 `ReaderDetail.info.overdueLoans`，已修 `legacy_api_adapter.h:350` 与 `main.cpp:1251,1352`。只改测试代码，未改业务逻辑/DTO；复测 6/6 套全绿，生产库零写入。
