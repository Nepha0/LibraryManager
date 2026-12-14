-- ============================================================================
-- seed_reservation_test.sql
-- 用途：为「图书预约」功能测试制造前置条件（方案甲：生产库 + UNDO 段）
-- 日期：2026-12-11
--
-- 设计原则（与 seed_recommendation_loans.sql 一致）：
--   1. 事务原子性：EXIT HANDLER 捕获任何异常 → ROLLBACK → RESIGNAL
--   2. 行锁：读者行、副本行均 SELECT ... FOR UPDATE
--   3. 读者资格：档案 active、关联账号 active（无账号按 COALESCE(u.active,1)=1）、借阅上限
--   4. 副本校验：副本存在、在馆 available、无重复在借
--   5. 记录与实体册一致：在借 → book_copies.status='borrowed'
--   6. 操作日志：detail 带 [RESV-SEED] 标记便于撤销
--   7. 生成列：active_copy_id / active_rid 均为 STORED 生成列，INSERT 列清单绝不出现
--
-- 前置条件：reservations 表必须为空（防止与既有预约数据混淆）
-- 幂等性：非幂等。重复执行前须先执行文末 UNDO 段。
--
-- 造数分工：
--   新建 R003 / R004 两个无账号临时读者（蓄水池），只用于借空，不在前端预约
--   书A《围城》(id=46) 4 副本 104,105,138,139 全部借给 R003 → 制造「无 available」
--   书B《百年孤独》(id=47) 4 副本 106,107,140,141 全部借给 R004 → 制造「无 available」
--   预约者用已有账号的 R001 / R002（在借各 1 本，办理取书不会撞上限）
-- ============================================================================

USE library_manager;

-- ---------- 0. 备份（UNDO 的数据来源，只建一次）----------
DROP TABLE IF EXISTS readers_bak_before_resv_seed;
CREATE TABLE readers_bak_before_resv_seed AS SELECT * FROM readers;

DROP TABLE IF EXISTS loans_bak_before_resv_seed;
CREATE TABLE loans_bak_before_resv_seed AS SELECT * FROM loans;

DROP TABLE IF EXISTS copies_bak_before_resv_seed;
CREATE TABLE copies_bak_before_resv_seed AS
    SELECT id, copy_code, book_id, status FROM book_copies;

DROP TABLE IF EXISTS resv_bak_before_resv_seed;
CREATE TABLE resv_bak_before_resv_seed AS SELECT * FROM reservations;


-- ---------- 1. 单笔借空过程 ----------
DROP PROCEDURE IF EXISTS sp_resv_seed_one_loan;

DELIMITER $$
CREATE PROCEDURE sp_resv_seed_one_loan(
    IN p_reader_no VARCHAR(30),
    IN p_copy_id   BIGINT UNSIGNED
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

    -- (1) 读者行加锁 + 资格校验（对应 checkReaderEligibility）
    SELECT r.id, r.active, COALESCE(u.active, 1)
      INTO v_reader_id, v_reader_act, v_user_act
      FROM readers r
      LEFT JOIN users u ON u.id = r.user_id
     WHERE r.reader_no = p_reader_no
       FOR UPDATE;

    IF v_reader_id IS NULL THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[RESV-SEED] 读者编号不存在';
    END IF;
    IF v_reader_act <> 1 THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[RESV-SEED] 读者档案已停用';
    END IF;
    IF v_user_act <> 1 THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[RESV-SEED] 关联账号已停用';
    END IF;

    -- (2) 副本行加锁 + 图书/副本校验
    SELECT bc.book_id, bc.status, b.status
      INTO v_book_id, v_copy_status, v_book_status
      FROM book_copies bc
      JOIN books b ON b.id = bc.book_id
     WHERE bc.id = p_copy_id
       FOR UPDATE;

    IF v_book_id IS NULL THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[RESV-SEED] 副本不存在';
    END IF;
    IF LOWER(v_book_status) = 'shelved_off' THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[RESV-SEED] 图书已下架，不可借阅';
    END IF;
    IF v_copy_status <> 'available' THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[RESV-SEED] 副本当前不可借';
    END IF;

    -- (3) 双保险：同一副本不允许两条未归还记录
    SELECT COUNT(*) INTO v_cnt
      FROM loans WHERE copy_id = p_copy_id AND returned_at IS NULL;
    IF v_cnt > 0 THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[RESV-SEED] 该副本已有在借记录';
    END IF;

    -- (4) 借阅上限
    SELECT CAST(param_value AS UNSIGNED) INTO v_limit
      FROM system_params WHERE param_key = 'borrow_limit';
    SELECT COUNT(*) INTO v_cnt
      FROM loans WHERE reader_id = v_reader_id AND returned_at IS NULL;
    IF v_cnt >= v_limit THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[RESV-SEED] 读者已达借阅上限';
    END IF;

    -- (5) 写入借阅记录（active_copy_id 为生成列，禁止出现在 INSERT 列清单）
    INSERT INTO loans (copy_id, reader_id, book_id, renew_count,
                       borrowed_at, due_at, returned_at)
    VALUES (p_copy_id, v_reader_id, v_book_id, 0,
            CURDATE(), DATE_ADD(CURDATE(), INTERVAL 30 DAY), NULL);
    SET v_loan_id = LAST_INSERT_ID();

    -- (6) 副本 → borrowed，乐观锁校验
    UPDATE book_copies SET status = 'borrowed'
     WHERE id = p_copy_id AND status = 'available';
    IF ROW_COUNT() <> 1 THEN
        SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = '[RESV-SEED] 副本状态已变化，写入回滚';
    END IF;

    -- (7) 操作日志（operator = admin id 1）
    INSERT INTO operation_logs
        (operator_user_id, operator_name, action_type, target_type,
         target_id, detail, created_at)
    VALUES
        (1, 'admin', 'RESV_SEED_BORROW', 'loan', CAST(v_loan_id AS CHAR),
         CONCAT('[RESV-SEED] ', p_reader_no, ' 副本#', p_copy_id,
                ' 借空以构造预约前置（在借）'),
         NOW());
END$$
DELIMITER ;


-- ---------- 2. 主过程：前置检查 + 单一事务 + 批量调用 ----------
DROP PROCEDURE IF EXISTS sp_seed_reservation_test;

DELIMITER $$
CREATE PROCEDURE sp_seed_reservation_test()
BEGIN
    DECLARE EXIT HANDLER FOR SQLEXCEPTION
    BEGIN
        ROLLBACK;
        RESIGNAL;
    END;

    -- 前置检查：防止与既有预约数据混淆
    IF (SELECT COUNT(*) FROM reservations) > 0 THEN
        SIGNAL SQLSTATE '45000'
            SET MESSAGE_TEXT = '[RESV-SEED] reservations 表非空，请先执行 UNDO 段再重试';
    END IF;

    START TRANSACTION;

    -- 新建蓄水池读者（放在事务内，失败随事务回滚，不留半截档案）
    INSERT INTO readers (reader_no, name, active)
    VALUES ('R003', '预约测试读者C', 1),
           ('R004', '预约测试读者D', 1);

    -- 书A《围城》(id=46) 副本 104,105,138,139 → R003
    CALL sp_resv_seed_one_loan('R003', 104);
    CALL sp_resv_seed_one_loan('R003', 105);
    CALL sp_resv_seed_one_loan('R003', 138);
    CALL sp_resv_seed_one_loan('R003', 139);

    -- 书B《百年孤独》(id=47) 副本 106,107,140,141 → R004
    CALL sp_resv_seed_one_loan('R004', 106);
    CALL sp_resv_seed_one_loan('R004', 107);
    CALL sp_resv_seed_one_loan('R004', 140);
    CALL sp_resv_seed_one_loan('R004', 141);

    COMMIT;
END$$
DELIMITER ;


-- ---------- 3. 执行 ----------
CALL sp_seed_reservation_test();


-- ---------- 4. 验证查询（只读）----------
SELECT '=== 借空后两书副本状态（avail 应为 0）===' AS info;
SELECT b.id, b.title, b.isbn, COUNT(p.id) AS copies,
       SUM(p.status='available') AS avail,
       SUM(p.status='borrowed')  AS borrowed,
       SUM(p.status='reserved')  AS reserved
  FROM books b JOIN book_copies p ON p.book_id = b.id
 WHERE b.id IN (46, 47)
 GROUP BY b.id;

SELECT '=== 蓄水池读者在借数（各应为 4，上限 5）===' AS info;
SELECT r.reader_no, r.name, COUNT(l.id) AS active_loans
  FROM readers r LEFT JOIN loans l ON l.reader_id = r.id AND l.returned_at IS NULL
 WHERE r.reader_no IN ('R003','R004')
 GROUP BY r.id;

SELECT '=== 预约者在借数（各应为 1，办理取书有余量）===' AS info;
SELECT r.reader_no, r.name, COUNT(l.id) AS active_loans
  FROM readers r LEFT JOIN loans l ON l.reader_id = r.id AND l.returned_at IS NULL
 WHERE r.reader_no IN ('R001','R002')
 GROUP BY r.id;

SELECT '=== 新增借阅记录明细 ===' AS info;
SELECT l.id, r.reader_no, bc.copy_code, b.title,
       l.borrowed_at, l.due_at, l.returned_at
  FROM loans l JOIN readers r ON r.id = l.reader_id
  JOIN book_copies bc ON bc.id = l.copy_id
  JOIN books b ON b.id = l.book_id
 WHERE l.id > (SELECT MAX(id) FROM loans_bak_before_resv_seed)
 ORDER BY l.id;

SELECT '=== 预约表现状（应为空）===' AS info;
SELECT COUNT(*) AS n FROM reservations;

SELECT '=== [RESV-SEED] 日志数（应为 8）===' AS info;
SELECT COUNT(*) AS n FROM operation_logs WHERE detail LIKE '[RESV-SEED]%';


-- ============================================================================
-- UNDO 段（需人工手动解除注释执行；不是自动回滚）
-- 作用：撤销本脚本的全部可逆修改。删除顺序遵循外键依赖：
--   1) 删除测试期间产生的预约记录（前端手动测试会产生）
--   2) 恢复副本状态（从备份表）
--   3) 删除本脚本新增的借阅记录（按备份表 MAX(id) 之后的所有 id）
--   4) 删除 [RESV-SEED] 标记的操作日志
--   5) 删除新建的 R003 / R004（须在 1、3 之后，否则 FK 阻止）
-- 注意：loans.active_copy_id / reservations.active_rid 是 STORED 生成列，
--       若需 INSERT 恢复记录，列清单中不能带生成列；本 UNDO 只删不插，故安全。
-- ----------------------------------------------------------------------------
-- DELETE FROM reservations
--  WHERE id > COALESCE((SELECT MAX(id) FROM resv_bak_before_resv_seed), 0);
--
-- UPDATE book_copies bc
--   JOIN copies_bak_before_resv_seed b ON b.id = bc.id
--   SET bc.status = b.status;
--
-- DELETE FROM loans
--  WHERE id > COALESCE((SELECT MAX(id) FROM loans_bak_before_resv_seed), 0);
--
-- DELETE FROM operation_logs WHERE detail LIKE '[RESV-SEED]%';
--
-- DELETE FROM readers WHERE reader_no IN ('R003','R004');
--
-- SELECT 'after undo' AS step,
--        (SELECT COUNT(*) FROM readers) AS readers_left,
--        (SELECT COUNT(*) FROM loans) AS loans_left,
--        (SELECT COUNT(*) FROM reservations) AS resv_left,
--        (SELECT SUM(status='borrowed') FROM book_copies
--          WHERE book_id IN (46,47)) AS borrowed_left;
-- ============================================================================
