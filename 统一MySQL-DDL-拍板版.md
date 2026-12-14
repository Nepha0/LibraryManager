# 统一 MySQL DDL · 拍板版 V1.1

> **唯一可执行的空库建库脚本**：同目录 **`统一MySQL-DDL-V1.1-干净版.sql`**——本文第一节的建表 SQL 仅作阅读对照，两者若有出入，一律以干净版 .sql 文件为准（避免再次出现字段名分裂）。
> **定位**：全组唯一表结构基线。以 B 现库为底座修订（命名、类型风格、QODBC 连接方式全部保留 B 的），只补需求必需的列与状态。
> **已拍板的口径**：引擎 InnoDB、utf8mb4_unicode_ci、主键 BIGINT UNSIGNED、枚举值**小写**、业务日期用 DATE / 记录时间用 DATETIME、表名沿用 B 的、ISBN 数据库级全局唯一、**loans 日期列保留 `_at` 后缀（borrowed_at/due_at/returned_at），类型 DATE**。
> **对 C**：C 未开工，直接按本 DDL 实现借阅/归还/续借/预约，无需任何历史负担。

> **V1.1 修订记录（2026-11-23，采纳 B 的审阅反馈）**
> 1. 修正 V1.0 的字段名分裂：完整 DDL 原用 `borrowed_date/due_date/returned_date`，而增量脚本与 B 现库用 `_at`——现**全库统一 `_at`**，《致后端B三点疑问的答复.md》里的 `returned_date` 笔误同步更正。
> 2. 增量升级脚本不再内嵌本文档，改为独立文件 **003_unified_schema_v1.sql**（见同目录）：完整建表 DDL 只用于空库；旧库必须走版本化迁移，且迁移逐语句幂等。
> 3. 迁移脚本补齐：`CREATE TABLE IF NOT EXISTS reservations`（当前旧库只有 8 张表）、`book_id` 先回填后加 NOT NULL、`operator_name` 回填、`updated_at ON UPDATE` 对齐、日期判断用 `CURRENT_DATE`。
> 4. `schema_migrations` 记录迁移版本，`001/002` 历史脚本不改。
>
> **V1.1.1 补丁（同日，第二轮审阅反馈）**：① `publish_year` 回填/检查/DROP 全部改为条件执行（第二次运行不再引用已删列）；② `max_renew_times` 改 `INSERT IGNORE`（只补缺失键，不覆盖管理员配置）；③ 执行器需改造以支持嵌套 PREPARE 冲突——补丁见 **`003执行器改造说明.md`**（B 侧改动，A 不动共享脚本）。

## 一、完整 DDL（全新建库用，可直接替换 001+002 的表定义部分）

```sql
-- library_manager 统一基线 V1.0（幂等，可重复执行）
SET NAMES utf8mb4;

-- 1. 用户账号表（B 原样保留）
CREATE TABLE IF NOT EXISTS users (
    id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    username VARCHAR(50) NOT NULL,
    display_name VARCHAR(100) NOT NULL,
    password_hash CHAR(64) NOT NULL,
    salt VARCHAR(64) NOT NULL,
    role ENUM('admin','librarian','reader') NOT NULL DEFAULT 'reader',
    active TINYINT(1) NOT NULL DEFAULT 1,
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
    PRIMARY KEY (id),
    UNIQUE KEY uk_users_username (username)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

-- 2. 读者表（B 原样保留；user_id 关联是个人中心必需）
CREATE TABLE IF NOT EXISTS readers (
    id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    user_id BIGINT UNSIGNED NULL,
    reader_no VARCHAR(30) NOT NULL,
    name VARCHAR(100) NOT NULL,
    phone VARCHAR(30) NULL,
    active TINYINT(1) NOT NULL DEFAULT 1,
    registered_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
    PRIMARY KEY (id),
    UNIQUE KEY uk_readers_reader_no (reader_no),
    UNIQUE KEY uk_readers_user_id (user_id),
    CONSTRAINT fk_readers_user FOREIGN KEY (user_id) REFERENCES users(id)
        ON UPDATE CASCADE ON DELETE RESTRICT
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

-- 3. 分类表（B 基础上 + description）
CREATE TABLE IF NOT EXISTS categories (
    id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    name VARCHAR(100) NOT NULL,
    description VARCHAR(255) NULL,
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (id),
    UNIQUE KEY uk_categories_name (name)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

-- 4. 图书表（B 基础上：publish_year→publish_date，+ intro/cover_path/status）
CREATE TABLE IF NOT EXISTS books (
    id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    isbn VARCHAR(64) NOT NULL,                        -- 全局唯一（含下架书）
    title VARCHAR(255) NOT NULL,
    author VARCHAR(255) NOT NULL DEFAULT '',
    publisher VARCHAR(255) NULL,
    publish_date DATE NULL,                           -- 年份筛选用 YEAR(publish_date)
    category_id BIGINT UNSIGNED NULL,                 -- 业务层校验必填，外键留空可容错
    intro TEXT NULL,
    cover_path VARCHAR(255) NULL,
    status ENUM('active','shelved_off') NOT NULL DEFAULT 'active',  -- 下架=逻辑删除
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
    PRIMARY KEY (id),
    UNIQUE KEY uk_books_isbn (isbn),
    KEY idx_books_category (category_id),
    KEY idx_books_title (title),
    CONSTRAINT fk_books_category FOREIGN KEY (category_id) REFERENCES categories(id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

-- 5. 馆藏副本表（B 基础上：状态 3→5 态，+ location/acquired_date/updated_at）
CREATE TABLE IF NOT EXISTS book_copies (
    id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    copy_code VARCHAR(96) NOT NULL,
    book_id BIGINT UNSIGNED NOT NULL,
    location VARCHAR(100) NOT NULL DEFAULT '',
    status ENUM('available','borrowed','reserved','maintenance','lost')
        NOT NULL DEFAULT 'available',                 -- 状态机唯一合法转换源在 A 的 CopyService
    acquired_date DATE NULL,
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
    PRIMARY KEY (id),
    UNIQUE KEY uk_copies_code (copy_code),
    KEY idx_copies_book (book_id, status),
    CONSTRAINT fk_copies_book FOREIGN KEY (book_id) REFERENCES books(id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

-- 6. 借阅记录表（B 基础上：+ book_id/renew_count，日期列保留 _at 并改 DATE；
--    不设 status 列——在借=returned_at IS NULL，逾期=在借且 due_at<CURRENT_DATE，单事实免双写）
CREATE TABLE IF NOT EXISTS loans (
    id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    copy_id BIGINT UNSIGNED NOT NULL,
    reader_id BIGINT UNSIGNED NOT NULL,
    book_id BIGINT UNSIGNED NOT NULL,                 -- 冗余列，免三表联查；C 写入时必须与 copy_id 对应
    borrowed_at DATE NOT NULL,
    due_at DATE NOT NULL,
    returned_at DATE NULL,
    renew_count INT NOT NULL DEFAULT 0,
    active_copy_id BIGINT UNSIGNED GENERATED ALWAYS AS
        (CASE WHEN returned_at IS NULL THEN copy_id ELSE NULL END) STORED,
    PRIMARY KEY (id),
    UNIQUE KEY uk_active_copy (active_copy_id),       -- 一副本同时仅一条有效借阅（数据库级）
    KEY idx_loans_reader (reader_id, returned_at),
    KEY idx_loans_book (book_id),
    CONSTRAINT fk_loans_copy   FOREIGN KEY (copy_id)   REFERENCES book_copies(id),
    CONSTRAINT fk_loans_reader FOREIGN KEY (reader_id) REFERENCES readers(id),
    CONSTRAINT fk_loans_book   FOREIGN KEY (book_id)   REFERENCES books(id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

-- 7. 预约表（B 基础上：状态 3→5 态，+ queue_no/pickup_deadline）
CREATE TABLE IF NOT EXISTS reservations (
    id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    book_id BIGINT UNSIGNED NOT NULL,
    reader_id BIGINT UNSIGNED NOT NULL,
    queue_no INT NOT NULL DEFAULT 0,                  -- 同书内排队序号（按申请时间维护）
    status ENUM('waiting','ready_to_pick','finished','cancelled','expired')
        NOT NULL DEFAULT 'waiting',
    requested_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    pickup_deadline DATETIME NULL,                    -- 转 ready_to_pick 时写入；超时→expired
    active_rid BIGINT UNSIGNED GENERATED ALWAYS AS
        (CASE WHEN status IN ('waiting','ready_to_pick') THEN reader_id ELSE NULL END) STORED,
    PRIMARY KEY (id),
    UNIQUE KEY uk_active_reservation (book_id, active_rid),  -- 同一读者同书仅一条有效预约
    KEY idx_res_book (book_id, status),
    CONSTRAINT fk_res_book   FOREIGN KEY (book_id)   REFERENCES books(id),
    CONSTRAINT fk_res_reader FOREIGN KEY (reader_id) REFERENCES readers(id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

-- 8. 系统参数表（B 原样保留；max_renew_times 默认 1→2）
CREATE TABLE IF NOT EXISTS system_params (
    param_key VARCHAR(50) NOT NULL,
    param_value VARCHAR(255) NOT NULL,
    description VARCHAR(255) NULL,
    updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
    PRIMARY KEY (param_key)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

INSERT IGNORE INTO system_params (param_key, param_value, description) VALUES
    ('borrow_period_days',      '30', '借阅期限，单位为天'),
    ('borrow_limit',            '5',  '每名读者最大借阅数量'),
    ('max_renew_times',         '2',  '每条借阅记录最大续借次数'),
    ('reservation_hold_days',   '3',  '预约待取保留期限，单位为天'),
    ('renew_period_days',       '15', '每次续借延长天数');

-- 9. 操作日志表（B 基础上 + operator_name，免 JOIN）
CREATE TABLE IF NOT EXISTS operation_logs (
    id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT,
    operator_user_id BIGINT UNSIGNED NULL,
    operator_name VARCHAR(100) NULL,
    action_type VARCHAR(50) NOT NULL,
    target_type VARCHAR(50) NOT NULL,
    target_id VARCHAR(64) NULL,
    detail TEXT NULL,
    created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (id),
    KEY idx_logs_operator (operator_user_id),
    KEY idx_logs_action_time (action_type, created_at),
    CONSTRAINT fk_logs_operator FOREIGN KEY (operator_user_id) REFERENCES users(id)
        ON UPDATE CASCADE ON DELETE SET NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;
```

## 二、B 现库增量迁移（独立文件，不再内嵌不可重复执行的 ALTER）

V1.0 内嵌的 ALTER 脚本存在三个致命问题：**不能直接执行**（旧库只有 8 表，没有 `reservations`）、**破坏现有初始化流程的幂等性**（`init-mysql.ps1` 每次都重跑迁移目录）、**`book_id` 直接 NOT NULL 会炸已有数据**。V1.1 全部修正，迁移脚本独立为同目录的 **`003_unified_schema_v1.sql`**，由 B 加入 `init-mysql.ps1` 的迁移列表（放在 `001/002` 之后）。

迁移脚本的设计约定：

| 约定 | 说明 |
|---|---|
| 不改写历史脚本 | `001_backend_b.sql` / `002_demo_catalog.sql` 保持原样，其他分支仍在使用 |
| 逐语句幂等 | 每条 ALTER 前查 `information_schema`，用 `PREPARE` 动态执行；重复运行不报"列已存在" |
| 版本记录 | 建 `schema_migrations` 表登记 `v1.1_unified`，供后续迁移与审计（`init-mysql.ps1` 可据此决定是否跳过，但即使不判断，脚本本身也能重复跑） |
| 先建表后补列 | `CREATE TABLE IF NOT EXISTS reservations` 完整定义，不假设旧库有这张表 |
| 先回填后约束 | `book_id` 先以 NULL 加入 → 从 `book_copies.book_id` 回填 → 核对无 NULL → 才加 NOT NULL 和外键；`operator_name` 同理先回填 `users.display_name/username` 快照 |
| 数据优先 | `books.publish_year` 先回填 `publish_date`（`STR_TO_DATE(CONCAT(publish_year,'-01-01'),'%Y-%m-%d')`），核对后再 DROP，不丢原始年份 |
| 行为对齐 | `updated_at` 统一带 `ON UPDATE CURRENT_TIMESTAMP`；日期判断统一 `returned_at IS NULL AND due_at < CURRENT_DATE` |
| 执行格式 | 每条 SQL 独占一行、行尾分号（兼容 `init-mysql.ps1` 按行拆分 + PREPARE 的执行方式）；不使用 `DELIMITER`/存储过程 |

**验收顺序**：先在 `library_manager_smoke` 上执行并跑全套冒烟测试 → 备份 `library_manager` → 正式库执行 → A/B/C/F 在同一 schema 联调。

## 三、与现状的逐表对照

| 表 | B 现状 | 拍板版变化 | 性质 |
|---|---|---|---|
| users | — | **不变** | ✅ |
| readers | — | **不变** | ✅ |
| categories | 仅 id+name | + description、created_at | 补列 |
| books | publish_year；无简介/封面/状态 | publish_year→publish_date；+ intro/cover_path/status/updated_at + 2 索引 | 补列+改列 |
| book_copies | 3 态；无位置/入藏 | **ENUM 3→5 态**；+ location/acquired_date/created_at/updated_at | 🔴 关键 |
| loans | 无 book_id/renew_count；DATETIME；列名 `_at` | + book_id/renew_count；日期列保留 `_at` 且 DATETIME→DATE；+ book 索引 | 🔴 关键 |
| reservations | 3 态；无排队/截止 | **ENUM 3→5 态**；+ queue_no/pickup_deadline；+ 有效预约唯一约束 | 🔴 关键 |
| system_params | max_renew_times=1 | 默认值→2（键名/列名不动）；旧库已有配置不覆盖，仅缺键时补 2 | 改默认值 |
| operation_logs | 无操作人姓名 | + operator_name | 补列 |

**拍板要点说明**：① `loans` 不设 status 列——在借/已还/逾期全部可由 `returned_at` 与 `due_at` 推导，避免"状态列与日期列不一致"的双写脏数据；② 副本 5 态与预约 5 态是需求 2.2/4.2 明文，无取舍空间；③ ISBN 全局唯一 + 下架书重录时业务层提示"可恢复上架"；④ 同读者同书防重复预约用生成列唯一约束在数据库层兜底（与"一副本一有效借阅"同一手法）。

## 四、后端 A 需要修改的地方（拍板后开工，约 1.5~2 天）

| # | 修改项 | 说明 |
|---|---|---|
| A1 | 表名替换 | `copies→book_copies`、`borrow_records→loans`（SQL 字符串机械替换） |
| A2 | 枚举值小写化 | contract.h 常量 + 测试字面量：`AVAILABLE→available` 等全套 |
| A3 | 字段名对齐 | `card_no→reader_no`、`barcode→copy_code`、users 的 `name→display_name`、`registered_at` 对齐 |
| A4 | ISBN 校验改全局唯一 | 数据库层 UNIQUE 兜底；业务层报错文案改为"已存在（下架状态），可恢复上架" |
| A5 | loans 无 status 列 | `hasActiveBorrow` 等判断改 `returned_at IS NULL`；逾期判断改 `due_at < CURRENT_DATE`（DATE 类型勿用 CURRENT_TIMESTAMP） |
| A6 | 日期类型 | books.publish_date、loans 三列（borrowed_at/due_at/returned_at 列名不变）、copies.acquired_date：TEXT→QDate/DATE 读写 |
| A7 | 参数键名 | `loan_period_days→borrow_period_days`、`loan_limit→borrow_limit`、`max_renew_count→max_renew_times` |
| A8 | 连接层 | DatabaseManager 改 QODBC+DSN（照 B 的 `common/database.cpp` 路线），schema 不再由 C++ 内嵌；**保留 SQLite 作为测试回退双驱动**（配置切换，不入库交付主线） |
| A9 | books 新字段 | intro/cover_path/status 进 CRUD、列表筛选、导入导出列 |
| A10 | 回归 | 25 用例全部适配重跑 + GUI/demo 复验 + **中文读写往返实测（R1 风险）** |

## 五、后端 B 需要修改的地方（比 A 少得多）

| # | 修改项 | 说明 |
|---|---|---|
| B1 | 执行迁移脚本 | 将 `003_unified_schema_v1.sql` 加入 `init-mysql.ps1` 迁移列表（001/002 之后），先在 `library_manager_smoke` 跑通再升级 `library_manager`；迁移可重复执行 |
| B2 | 连接校验表清单 | `database.cpp` 校验 8 表 → 9 表（补 `reservations`） |
| B3 | 涉及被改列的既有代码 | 若已有代码读写 `publish_year`/book_copies 状态，字段取值同步；borrow/预约逻辑若已写需按新状态值对齐（未写则无成本） |
| B4 | 日期判断 | 逾期/在借判断若已写：`CURRENT_TIMESTAMP` → `CURRENT_DATE`（DATE 与 DATETIME 隐式比较风险） |
| B5 | 操作日志快照 | `OperationLogService::record()` 写 `operator_name`；查询优先读快照列，不再完全依赖 JOIN users |
| B6 | max_renew_times | **默认值**改为 2：空库 seed=2；旧库仅在键缺失时 `INSERT IGNORE` 补 2，**已有值（管理员可能改过）绝不覆盖**。测试不要硬编码旧默认值，改为读取并在测试后恢复原值 |
| B7 | 冒烟测试数据 | 迁移后补 1 条 `maintenance`/`reserved` 副本演示数据（可选） |
| — | **无需修改** | users/readers 全部、QODBC 连接方式、一副本一有效借阅的生成列约束、参数键名与列名 |
