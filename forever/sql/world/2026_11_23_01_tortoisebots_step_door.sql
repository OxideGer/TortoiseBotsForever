-- Dungeon plans: a gossip row's door object (`ai_dungeon_step`.`door`).
--
-- A door that one NPC opens can be a different row per team: Shadowfang Keep's courtyard door 18895 is opened by
-- Deathstalker Adamant (3849) for the Horde, and the plan holds a second row for the Alliance. `door` names the game
-- object beside the gossip NPC (0: none) so the run can tell an already-open door from a shut one before it orders the
-- talk, and name the door when the NPC is gone or dead and the door is shut. Only a `gossip` row reads it: an `open`
-- row's own `entry` is the object it uses.
--
-- ForeverCore applies this folder only, in file-name order, and reruns a changed file: this name must sort before every
-- plan file that inserts `door` (the Shadowfang Keep seed 2026_11_23_27 does), so a fresh or upgraded database has the
-- column when the seed runs. The Turtle migrations add the same column in their own folder. Idempotent: the column is
-- added through information_schema + PREPARE (MySQL 8 and MariaDB). Never edit this file once applied; add a newer
-- migration.

SET @s := (SELECT IF(COUNT(*) = 0,
  'ALTER TABLE `ai_dungeon_step` ADD COLUMN `door` int unsigned NOT NULL DEFAULT 0 AFTER `param`',
  'DO 0')
  FROM information_schema.COLUMNS
  WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'ai_dungeon_step' AND COLUMN_NAME = 'door');
PREPARE stmt FROM @s;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
