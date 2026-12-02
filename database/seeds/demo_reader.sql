-- Seed the reader account only for the original demo profile.
START TRANSACTION;

INSERT INTO users (username, display_name, password_hash, salt, role)
SELECT 'reader', r.name, SHA2(CONCAT('library-reader-demo-salt', 'reader123'), 256),
       'library-reader-demo-salt', 'reader'
FROM readers r
WHERE r.reader_no = 'R001' AND r.name = '演示读者' AND r.active = 1
  AND r.user_id IS NULL
  AND NOT EXISTS (SELECT 1 FROM users WHERE username = 'reader');

UPDATE readers r
JOIN users u ON u.username = 'reader' AND u.role = 'reader' AND u.active = 1
    AND u.salt = 'library-reader-demo-salt'
    AND u.password_hash = SHA2(CONCAT(u.salt, 'reader123'), 256)
LEFT JOIN readers existing ON existing.user_id = u.id
SET r.user_id = u.id
WHERE r.reader_no = 'R001' AND r.name = '演示读者' AND r.active = 1
  AND r.user_id IS NULL AND existing.id IS NULL;

COMMIT;
