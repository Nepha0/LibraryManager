-- ============================================================================
-- seed_recommendation_loans.sql
-- 用途：为「图书推荐」算法测试批量写入演示借阅记录（R001 + R002）
-- 日期：2026-12-10
--
-- 设计原则（逐条复刻 BorrowService::borrow / CirculationService::borrowBook）：
--   1. 事务原子性：EXIT HANDLER 捕获任何异常 → ROLLBACK → RESIGNAL
--   2. 行锁：读者行、副本行均 SELECT ... FOR UPDATE
--   3. 读者资格：档案 active、关联账号 active、借阅上限 borrow_limit
--   4. 副本校验：副本存在、图书未下架、在借副本必须 available
--   5. 双保险：同一副本不允许两条未归还记录（对应 uk_active_copy）
--   6. 记录与实体册状态一致：在借 → book_copies.status='borrowed'，乐观锁校验
--   7. 操作日志：写入 operation_logs，detail 带 [SEED] 标记便于撤销
--   8. 生成列：active_copy_id 是 STORED 生成列，INSERT 列清单中绝不出现
--
-- 前置条件：loans 表必须为空（防止覆盖您手工录入的测试数据）
-- 幂等性：非幂等。重复执行前须先执行文末 UNDO 段。
-- ============================================================================


-- ---------- 0. 备份（UNDO 的数据来源）----------
-- 只建一次；保存的是执行前快照。若已存在请先人工确认再重建。
DROP TABLE IF EXISTS loans_bak_before_seed;
CREATE TABLE loans_bak_before_seed AS SELECT * FROM loans;

DROP TABLE IF EXISTS copies_bak_before_seed;
CREATE TABLE copies_bak_before_seed AS
    SELECT id, copy_code, book_id, status FROM book_copies;


-- ---------- 1. 单笔借阅写入过程 ----------
DROP PROCEDURE IF EXISTS sp_seed_one_loan;

DELIMITER $$
CREATE PROCEDURE sp_seed_one_loan(
    IN p_reader_no   VARCHAR(50),
    IN p_copy_id     BIGINT UNSIGNED,
    IN p_borrowed_at DATE,
    IN p_due_at      DATE,
    IN p_returned_at DATE          -- NULL 表示在借，非 NULL 表示已归还（历史记录）
)
BEGIN
    DECLARE v_reader_id    BIGINT UNSIGNED;
    DECLARE v_reader_act   TINYINT;
    DECLARE v_user_act     TINYINT;
    DECLARE v_book_id      BIGINT UNSIGNED;
    DECLARE v_book_status  VARCHAR(20);
    DECLARE v_copy_status  VARCHAR(20);
    DECLARE v_cnt          INT;
    DECLARE v_limit        INT;
    DECLARE v_loan_id      BIGINT UNSIGNED;
    DECLARE v_is_active    TINYINT DEFAULT 0;

    -- (1) 读者行加锁 + 资格校验（对应 checkReaderEligibility）
    SELECT r.id, r.active, COALESCE(u.active, 1)
      INTO v_reader_id, v_reader_act, v_user_act
      FROM readers r
      LEFT JOIN users u ON u.id = r.user_id
     WHERE r.reader_no = p_reader_no
       FOR UPDATE;

    IF v_reader_id IS NULL THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[SEED] 读者编号不存在';
    END IF;
    IF v_reader_act <> 1 THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[SEED] 读者档案已停用';
    END IF;
    IF v_user_act <> 1 THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[SEED] 关联账号已停用';
    END IF;

    -- (2) 副本行加锁 + 图书/副本校验（对应 getCopyByBarcode）
    SELECT bc.book_id, bc.status, b.status
      INTO v_book_id, v_copy_status, v_book_status
      FROM book_copies bc
      JOIN books b ON b.id = bc.book_id
     WHERE bc.id = p_copy_id
       FOR UPDATE;

    IF v_book_id IS NULL THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[SEED] 副本不存在';
    END IF;
    IF LOWER(v_book_status) = 'shelved_off' THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[SEED] 图书已下架，不可借阅';
    END IF;
    -- 日期合法性：到期不早于借出；归还不早于借出
    IF p_due_at < p_borrowed_at THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[SEED] due_at 早于 borrowed_at';
    END IF;
    IF p_returned_at IS NOT NULL AND p_returned_at < p_borrowed_at THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[SEED] returned_at 早于 borrowed_at';
    END IF;

    -- (3) 在借分支的额外校验
    IF p_returned_at IS NULL THEN
        SET v_is_active = 1;

        -- 双保险：同一副本不允许两条未归还记录（数据库 uk_active_copy 兜底）
        SELECT COUNT(*) INTO v_cnt
          FROM loans WHERE copy_id = p_copy_id AND returned_at IS NULL;
        IF v_cnt > 0 THEN
            SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[SEED] 该副本已有在借记录';
        END IF;

        -- 副本必须是在馆可借
        IF v_copy_status <> 'available' THEN
            SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[SEED] 副本当前不可借';
        END IF;

        -- 借阅上限（对应系统参数 borrow_limit）
        SELECT CAST(param_value AS UNSIGNED) INTO v_limit
          FROM system_params WHERE param_key = 'borrow_limit';
        SELECT COUNT(*) INTO v_cnt
          FROM loans WHERE reader_id = v_reader_id AND returned_at IS NULL;
        IF v_cnt >= v_limit THEN
            SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[SEED] 读者已达借阅上限';
        END IF;
    END IF;

    -- (4) 写入借阅记录
    -- 注意：active_copy_id 为 STORED 生成列，禁止出现在 INSERT 列清单中
    INSERT INTO loans (copy_id, reader_id, book_id, renew_count,
                       borrowed_at, due_at, returned_at)
    VALUES (p_copy_id, v_reader_id, v_book_id, 0,
            p_borrowed_at, p_due_at, p_returned_at);
    SET v_loan_id = LAST_INSERT_ID();

    -- (5) 在借：副本 → borrowed，乐观锁校验受影响行数
    IF v_is_active = 1 THEN
        UPDATE book_copies SET status = 'borrowed'
         WHERE id = p_copy_id AND status = 'available';
        IF ROW_COUNT() <> 1 THEN
            SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[SEED] 副本状态已变化，写入回滚';
        END IF;
    END IF;

    -- (6) 操作日志（对应 OperationLogService::record，operator = admin id 1）
    INSERT INTO operation_logs
        (operator_user_id, operator_name, action_type, target_type,
         target_id, detail, created_at)
    VALUES
        (1, 'admin',
         IF(v_is_active = 1, 'LOAN_BORROW', 'SEED_HISTORY'),
         'loan', CAST(v_loan_id AS CHAR),
         CONCAT('[SEED] ', p_reader_no, ' 副本#', p_copy_id,
                ' 借入', p_borrowed_at,
                IF(p_returned_at IS NULL, '（在借）',
                   CONCAT(' 归还', p_returned_at))),
         NOW());
END$$
DELIMITER ;


-- ---------- 2. 主过程：前置检查 + 单一事务 + 批量调用 ----------
DROP PROCEDURE IF EXISTS sp_seed_recommendation_loans;

DELIMITER $$
CREATE PROCEDURE sp_seed_recommendation_loans()
BEGIN
    -- 任何异常 → 回滚全部 → 向上抛出，避免 mysql 客户端继续执行造成半截数据
    DECLARE EXIT HANDLER FOR SQLEXCEPTION
    BEGIN
        ROLLBACK;
        RESIGNAL;
    END;

    -- 前置检查：防止覆盖已录入的测试数据
    IF (SELECT COUNT(*) FROM loans) > 0 THEN
        SIGNAL SQLSTATE '45000'
            SET MESSAGE_TEXT = '[SEED] loans 表非空，请先执行 UNDO 段再重试';
    END IF;

    START TRANSACTION;

    -- 说明：所有日期用 DATE_SUB(CURDATE(), INTERVAL n DAY) 相对今天计算，
    --       保证无论何时运行，记录都落在「近 90 天」窗口内，热门信号始终有效。
    --       逾期笔的 due_at 设为已过期（T-21），可同时用于测逾期页。

    -- ===== R001（reader id=1）：喂个人偏好 + 全库热门 =====
    -- 已归还：城市与记忆(文学) ×2  → 偏好信号 文学=2
    CALL sp_seed_one_loan('R001', 1,  DATE_SUB(CURDATE(),INTERVAL 66 DAY), DATE_SUB(CURDATE(),INTERVAL 36 DAY), DATE_SUB(CURDATE(),INTERVAL 51 DAY));
    CALL sp_seed_one_loan('R001', 3,  DATE_SUB(CURDATE(),INTERVAL 40 DAY), DATE_SUB(CURDATE(),INTERVAL 10 DAY), DATE_SUB(CURDATE(),INTERVAL 23 DAY));

    -- 已归还：从零搭建 Qt 借阅系统(计算机) ×2 → 偏好信号 计算机=2
    CALL sp_seed_one_loan('R001', 12, DATE_SUB(CURDATE(),INTERVAL 61 DAY), DATE_SUB(CURDATE(),INTERVAL 31 DAY), DATE_SUB(CURDATE(),INTERVAL 46 DAY));
    CALL sp_seed_one_loan('R001', 13, DATE_SUB(CURDATE(),INTERVAL 35 DAY), DATE_SUB(CURDATE(),INTERVAL  5 DAY), DATE_SUB(CURDATE(),INTERVAL 19 DAY));

    -- 已归还：田野观测散页(cat NULL) → 只喂热门，不产生分类偏好
    CALL sp_seed_one_loan('R001', 26, DATE_SUB(CURDATE(),INTERVAL 53 DAY), DATE_SUB(CURDATE(),INTERVAL 23 DAY), DATE_SUB(CURDATE(),INTERVAL 38 DAY));

    -- 在借：Qt 桌面应用实践(计算机) copy#2 → 制造逾期（应还=T-21，已过期）
    -- 该副本状态将变为 borrowed；book#1 仍有 copy#4 可借
    CALL sp_seed_one_loan('R001', 2,  DATE_SUB(CURDATE(),INTERVAL 51 DAY), DATE_SUB(CURDATE(),INTERVAL 21 DAY), NULL);

    -- ===== R002（reader id=2）：只造已归还，喂全库热门给 R001 看 =====
    CALL sp_seed_one_loan('R002', 21, DATE_SUB(CURDATE(),INTERVAL 59 DAY), DATE_SUB(CURDATE(),INTERVAL 29 DAY), DATE_SUB(CURDATE(),INTERVAL 44 DAY)); -- 藏书票设计手记 艺术设计
    CALL sp_seed_one_loan('R002', 23, DATE_SUB(CURDATE(),INTERVAL 32 DAY), DATE_SUB(CURDATE(),INTERVAL  2 DAY), DATE_SUB(CURDATE(),INTERVAL 15 DAY)); -- 小狐狸的第一张借书证 儿童读物
    CALL sp_seed_one_loan('R002', 19, DATE_SUB(CURDATE(),INTERVAL 73 DAY), DATE_SUB(CURDATE(),INTERVAL 43 DAY), DATE_SUB(CURDATE(),INTERVAL 58 DAY)); -- 桥梁结构绘图入门 工程技术

    COMMIT;
END$$
DELIMITER ;


-- ---------- 3. 执行 ----------
CALL sp_seed_recommendation_loans();


-- ---------- 4. 验证查询（只读）----------
SELECT 'loans' AS tbl, COUNT(*) AS n FROM loans
UNION ALL
SELECT 'seed_logs', COUNT(*) FROM operation_logs WHERE detail LIKE '[SEED]%';

SELECT l.id, l.reader_id, bc.copy_code, b.title, c.name AS category,
       l.borrowed_at, l.due_at, l.returned_at,
       CASE WHEN l.returned_at IS NULL THEN '在借' ELSE '已还' END AS state
  FROM loans l
  JOIN book_copies bc ON bc.id = l.copy_id
  JOIN books b ON b.id = l.book_id
  LEFT JOIN categories c ON c.id = b.category_id
 ORDER BY l.reader_id, l.id;

SELECT id, copy_code, status FROM book_copies
 WHERE id IN (1,2,3,12,13,19,21,23,26) ORDER BY id;

-- 推荐算法等价查询（当前未改代码版，reader_id=1，90 天起点=动态）
SELECT b.id, b.title, c.name AS category,
       pref.frequency AS pref_freq, pop.frequency AS pop_freq
  FROM books b
  LEFT JOIN categories c ON c.id = b.category_id
  JOIN (SELECT book_id, COUNT(*) copy_total,
               SUM(CASE WHEN status='available' THEN 1 ELSE 0 END) available_count
          FROM book_copies GROUP BY book_id) stock ON stock.book_id = b.id
  LEFT JOIN (SELECT past.category_id, COUNT(*) frequency
               FROM loans hist JOIN books past ON past.id = hist.book_id
              WHERE hist.reader_id = 1 AND hist.returned_at IS NOT NULL
                AND past.category_id IS NOT NULL
              GROUP BY past.category_id
              ORDER BY frequency DESC, past.category_id LIMIT 3) pref
    ON pref.category_id = b.category_id
  LEFT JOIN (SELECT book_id, COUNT(*) frequency FROM loans
              WHERE borrowed_at >= DATE_SUB(CURDATE(), INTERVAL 90 DAY) GROUP BY book_id) pop
    ON pop.book_id = b.id
 WHERE b.status = 'active' AND stock.available_count > 0
   AND (pref.frequency IS NOT NULL OR pop.frequency IS NOT NULL)
   AND NOT EXISTS (SELECT 1 FROM loans seen
                    WHERE seen.reader_id = 1 AND seen.book_id = b.id)
 ORDER BY COALESCE(pref.frequency,0) DESC,
          COALESCE(pop.frequency,0) DESC, b.id
 LIMIT 10;


-- ============================================================================
-- UNDO 段（需人工手动解除注释执行；不是自动回滚）
-- 作用：撤销本脚本的全部可逆修改。
--   1) 恢复副本状态
--   2) 删除 [SEED] 日志
--   3) 删除本脚本新增的借阅记录（按备份表 MAX(id) 之后的所有 id 删除）
-- 注意：若备份时 loans 非空，UNDO 只删除新增记录，不会恢复被删的旧记录
--       —— 本脚本不删除任何旧记录，故该逻辑安全。
-- ----------------------------------------------------------------------------
-- UPDATE book_copies bc
--   JOIN copies_bak_before_seed b ON b.id = bc.id
--   SET bc.status = b.status;
--
-- DELETE FROM operation_logs WHERE detail LIKE '[SEED]%';
--
-- DELETE FROM loans
--  WHERE id > COALESCE((SELECT MAX(id) FROM loans_bak_before_seed), 0);
--
-- SELECT 'after undo' AS step, (SELECT COUNT(*) FROM loans) AS loans_left,
--        (SELECT COUNT(*) FROM operation_logs WHERE detail LIKE '[SEED]%') AS logs_left;
-- ============================================================================
