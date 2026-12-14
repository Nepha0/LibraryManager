# 异常场景测试执行报告：数据库连接失败

> **项目**：LibraryManager（课程演示版）  
> **文档性质**：异常场景测试执行证明  
> **执行日期**：2026-12-14  
> **对应评分项**：系统稳定性与测试 — 异常场景与运行稳定性（4 分）  
> **对应用例**：`docs/TEST_CASES.md` 第 3.6 节 `AUTO-STAB`（STAB-001 ~ STAB-003）  
> **基线**：与 `docs/FULL_TEST_REPORT.md` 同一版本，未修改业务代码  
> **数据隔离**：用不存在的 ODBC 数据源名模拟连接失败，未停止 MySQL 服务，未连接或写入任何数据库

---

## 一、结论

数据库连接失败路径已验证通过：程序识别失败、按失败码退出、不崩溃；错误提示包含原生 ODBC 错误码，可定位问题；成功路径与失败路径的退出码可区分。

---

## 二、执行明细

| 用例       | 命令 / 操作                                                                                  | 预期                                 | 实际                         | 结果 |
| -------- | ---------------------------------------------------------------------------------------- | ---------------------------------- | -------------------------- | -- |
| STAB-001 | `LIBRARYMANAGER_DSN=library_manager_missing_dsn`，运行 `LibraryManager.exe --ui-smoke-test` | 退出码 1，正常结束不崩溃                      | `EXIT_CODE=1`              | ✅  |
| STAB-002 | 同一无效 DSN，运行 `backend_b_smoke.exe`                                                        | 退出码 1，输出含“无法连接 MySQL 数据库”和 `IM002` | `EXIT_CODE=1`，stderr 输出见下节 | ✅  |
| STAB-003 | `LIBRARYMANAGER_DSN=library_data`，运行 `LibraryManager.exe --ui-smoke-test`                | 退出码 0                              | `CONTROL_EXIT_CODE=0`      | ✅  |

> 运行前把 `C:\Qt\6.12.0\mingw_64\bin` 置于 PATH 最前，避开 `miniconda3\Library\bin\Qt6Core.dll` 抢先加载导致的 `0xC0000139`。GUI 子系统程序用 `Start-Process -Wait -PassThru` 取退出码。

---

## 三、原始输出摘录

STAB-001（主程序，无效 DSN）：

```text
EXIT_CODE=1
--- STDOUT ---
（空）
--- STDERR ---
（空）
```

STAB-002（后端 B smoke，无效 DSN）：

```text
EXIT_CODE=1
--- STDERR TAIL ---
[FAIL] Qt 通过 QODBC 连接 MySQL： 无法连接 MySQL 数据库：[Microsoft][ODBC 驱动程序管理器] 未发现数据源名称并且未指定默认驱动程序, IM002 QODBC: Unable to connect
```

STAB-003（主程序，有效 DSN 对照）：

```
CONTROL_EXIT_CODE=0
```

---

## 四、为什么错误文案由后端 B smoke 佐证

两条命令走的是同一条失败路径：

1. `app/main.cpp:53` 调用 `Database::initialize*()`，失败后 `main.cpp:54` 输出错误、`return 1`；
2. `common/database.cpp:70-75` 在 `QSqlDatabase::open()` 失败时生成 `无法连接 MySQL 数据库：<ODBC 原生错误>`。

主程序是 GUI 子系统，`qCritical()` 的文本写入 Windows 调试通道，重定向到文件时为空；后端 B smoke 是控制台程序，同一条错误路径的输出可以被捕获。因此用 B smoke 的输出证明错误文案，用主程序的退出码证明失败行为，两者互为补充，不做超出实际输出的断言。

---

## 五、安全性说明

- **未停止 MySQL 服务**，不影响任何正在使用数据库的其他程序。
- **未连接生产库 `library_manager`**，也未连接 `library_manager_smoke`；无效 DSN 在 ODBC 驱动管理器阶段即失败。
- 无效 DSN 名 `library_manager_missing_dsn` 是虚构名称，不是任何真实数据源或凭据。
- 对照用例 STAB-003 只运行既有 UI 冒烟，与 `FULL_TEST_REPORT.md` 中已执行的内容一致。

---

---

## 六、证据索引

| 文档                           | 用途                   |
| ---------------------------- | -------------------- |
| `docs/TEST_CASES.md` 第 3.6 节 | `AUTO-STAB` 用例设计     |
| `docs/FULL_TEST_REPORT.md`   | 原 6 套全量测试结果与生产库零写入确认 |
| `common/database.cpp:70-75`  | 连接失败错误文案来源           |
| `app/main.cpp:51-60`         | 主程序失败退出路径            |
