# 全量业务测试执行报告

> **项目**：LibraryManager（课程演示版）  
> **文档性质**：测试执行结果 + 收尾记录  
> **执行日期**：2026-12-13  
> **复测时间**：2026-12-13 13:05–13:18  
> **执行方式**：编译并运行项目自带的六套测试资产（主程序 service smoke / UI smoke、backend-a QTest、backend-b smoke、backend-c QTest + 边界套件）  
> **基线版本**：PR #12 合并后（main HEAD = `cbefd6c`），叠加本地未提交改动  
> **本轮范围**：先修复两处“测试层失配”，再重跑全量测试，更新报告口径；未新增业务功能，未改业务逻辑  
> **数据库隔离**：所有涉及 MySQL 的套件均使用独立库 `library_manager_smoke`，且每个套件运行前 DROP 后重建；backend-a / backend-c 使用内存 SQLite；生产库 `library_manager` 全程零写入

---

## 一、测试汇总

| 测试套件              | 运行方式                                  | 结果                      | 说明                                          |
| ----------------- | ------------------------------------- | ----------------------- | ------------------------------------------- |
| 主程序服务层 smoke      | `LibraryManager.exe --smoke-test`     | ✅ 退出码 0                 | 登录 / 读者 / 推荐 / 续借 / 借还 / 预约取书 / 权限 / 系统管理全过 |
| UI 冒烟             | `LibraryManager.exe --ui-smoke-test`  | ✅ 退出码 0                 | 界面初始化、演示读者登录、检索、退出冒烟通过                      |
| 后端 C 原 QTest      | `backend_c_tests.exe`（内存 SQLite）      | ✅ 退出码 0                 | 输出 `Backend C smoke test passed.`           |
| 后端 C 边界套件（PR #12） | `backend_c_edge_tests.exe`（内存 SQLite） | ✅ 140 通过 / 0 失败 / 0 观察项 | 9 场景：借还 / 预约 / 续借 / 逾期 / 个人中心边界             |
| 后端 A QTest        | `backend_a_tests.exe`（内存 SQLite）      | ✅ 25 通过 / 0 失败          | 输出 `Totals: 25 passed, 0 failed, 0 skipped` |
| 后端 B smoke        | `backend_b_smoke.exe`（独立库）            | ✅ 135 PASS / 0 FAIL     | 输出 `Backend B smoke test passed.`           |

**汇总：6 / 6 套通过，0 失败，0 待决。**

**生产库未被触碰**：复测前后均为 `books=23 / loans=26 / reservations=5`（另有 `users=3 / readers=4 / copies=82`），本轮零写入。

---

## 二、执行明细

### 2.1 测试库初始化

- 每个涉及 MySQL 的套件运行前，先删除并重建 `library_manager_smoke`，再按序灌入 5 个迁移 / seed 文件：
  - `migrations/mysql/001_backend_b.sql`
  - `migrations/mysql/002_demo_catalog.sql`
  - `migrations/mysql/003_unified_schema_v1.sql`
  - `seeds/demo_catalog.sql`
  - `seeds/demo_reader.sql`
- 初始化后快照：`users=2 / readers=1 / books=16 / copies=24 / loans=0 / reservations=0`。
- 运行测试进程时需显式设置 `LIBRARYMANAGER_DSN=library_data`；否则 Qt 侧 `QODBC` 找不到数据源，报 `IM002`。
- PR #12 合并后曾因 `.pro` 改动重跑 qmake；本轮源码改动均在已有 Makefile 覆盖范围内，已增量重编译 backend-a 测试、backend-b smoke、backend-c 两套测试与主程序。

### 2.2 运行坑与规避

- 系统 PATH 中 `miniconda3\Library\bin\Qt6Core.dll` 排在 Qt 之前，直接运行 exe 会报 `0xC0000139`。每次运行前把 `C:\Qt\6.12.0\mingw_64\bin` 置 PATH 最前。
- `LibraryManager.exe` 是 GUI 子系统程序，用 `Start-Process -Wait -PassThru` 取退出码，避免 shell 提前返回。

### 2.3 主程序 smoke / UI 冒烟

- 服务层 smoke：退出码 0，覆盖登录、读者、推荐、续借、借还、预约取书、权限、系统管理。
- UI 冒烟：退出码 0，覆盖界面初始化、演示读者登录、馆藏检索、退出。

### 2.4 后端 C（原 QTest + 边界套件）

- 原 QTest：退出码 0，输出 `== Backend C smoke test passed. ==`。
- 边界套件：9 个场景全部 PASS，140 断言 0 失败，含：
  - 借还上限 / 超时 / 重复；
  - 预约取书越权与惰性释放；
  - 归还队列顺序与队首顺延；
  - 续借 5 条规则与排队冲突；
  - 预约提交前置、唯一约束、取消 / 完成终态；
  - 逾期天数口径；
  - 个人中心与 `listLoans` 读者本人范围。

### 2.5 后端 A QTest

- 结果：`Totals: 25 passed, 0 failed, 0 skipped, 0 blacklisted`
- 覆盖：图书 CRUD、分页筛选、下架 / 删除、副本状态机合法与非法路径、维修报损权限、检索、分类 CRUD、CSV / XLSX 导入副本、空文件 / 非法格式、导出往返 CSV / XLSX、大文件导出。
- 本轮修复了重复 ISBN 用例的旧期望（详见第三节 3.1），复测后 25 / 25 全绿。

### 2.6 后端 B smoke

- 结果：135 条 `[PASS]`，0 条 `[FAIL]`，输出 `Backend B smoke test passed.`
- 覆盖：登录与权限、读者管理、账号绑定与停用、借还与借阅期限、操作日志、系统参数等。
- 本轮修复了测试代码中的 `ReaderDetail.overdueLoans` 历史遗留引用（详见第三节 3.2），编译与运行均通过。

---

## 三、测试层问题收尾

### 3.1 后端 A：`importCsvBooksErrorRows` 重复 ISBN 期望

**原现象**：`imported_rows` 期望 3、实际 4。

**根因**：CSV 中有一行 `EXIST1`，其 ISBN 在库内已存在。旧口径把“库内已有 ISBN”判为错误行；当前导入规则是“ISBN 已存在 → 复用书目，数量列为空时只复用、不重建书目”，该行应计入成功。属于测试期望未跟上业务变更，不是代码缺陷。

**修改**（仅测试代码）：

- `library-backend-a/tests/test_backend_a.cpp`
  - `imported_rows` 期望 `3 → 4`；
  - `error_rows` 期望 `6 → 5`；
  - `r.list.size()` 期望 `6 → 5`；
  - 删除“错误行含 `已存在`”断言；
  - 新增断言：错误原因中不应出现 `EXIST1`（库内重复不再报错）；
  - 保留“文件内重复 `N6` 仍报错”的断言。

**复测**：25 / 25 通过。

### 3.2 后端 B smoke：`ReaderDetail.overdueLoans` 历史失配

**根因**：当前 `ReaderDetail`（`library-backend-b/src/readers/readerservice.h`）只有 `info / username / totalLoans / returnedLoans`；逾期数在嵌套的 `ReaderInfo::overdueLoans` 中。但测试适配层与两处断言仍按旧结构访问 `ReaderDetail::overdueLoans`，导致编译失败。该失配来自契约适配提交 `39858cf`，与本轮业务改动无关。

**修改**（仅测试代码）：

- `library-backend-b/tests/legacy_api_adapter.h`：赋值改为 `detail.info.overdueLoans = ...`
- `library-backend-b/tests/main.cpp`：两处断言改为 `readerDetail->info.overdueLoans` / `borrowedReaderDetail->info.overdueLoans`

未修改后端 DTO、未给生产结构补字段，避免为测试污染业务接口。

**复测**：编译通过，135 PASS / 0 FAIL。

---

## 四、结论与答辩口径

1. **全量测试全绿**：主程序 smoke、UI smoke、后端 A QTest、后端 B smoke、后端 C 原 QTest 与边界套件共 6 套全部通过。
2. **两项待决问题已关闭**：重复 ISBN 导入口径已按“复用书目成功”同步到测试；`overdueLoans` 引用已按当前结构修正。
3. **业务代码未被本轮改动**：本轮只改 3 个测试文件（`test_backend_a.cpp`、`legacy_api_adapter.h`、`main.cpp`），未新增功能，未改业务逻辑。
4. **生产库零写入**：复测前后生产库数据快照一致（`books=23 / loans=26 / reservations=5`）。
5. **答辩建议口径**：核心业务流程已通过全量自动化与冒烟验证；此前报告中的两个红项属于测试层未同步，已修复并复测通过。演示时仍按已验证的馆务工作台路径展示：登录 → 馆藏 / 读者 → 借还 → 预约 → 推荐 / 个人中心。

---

## 五、附：关键命令与环境

```bash
# 运行前把 Qt 放在 PATH 最前，避开 miniconda 的 Qt6Core.dll
export PATH="/c/Qt/6.12.0/mingw_64/bin:/c/Qt/Tools/mingw1310_64/bin:$PATH"

# 后端 A QTest
backend_a_tests.exe

# 后端 B smoke（需 LIBRARYMANAGER_DSN=library_data，且 library_manager_smoke 已初始化）
backend_b_smoke.exe

# 后端 C
backend_c_tests.exe
backend_c_edge_tests.exe

# 主程序 smoke / UI smoke（GUI 子系统，用 Start-Process -Wait -PassThru 取退出码）
LibraryManager.exe --smoke-test
LibraryManager.exe --ui-smoke-test
```
