-- The run's must-interrupt spell list (`ai_dungeon_plan`.`interrupt_spells`, issue #783).
--
--   interrupt_spells  spell ids the party must kick during the run, best first: a pack healer's heal, a fear, a
--                     polymorph, a big AoE. A comma list as in `ai_dungeon_step`.`entries` ('' none), read once at
--                     startup (ai/playerbot/DungeonPlanMgr.cpp) into DungeonPlan::interruptSpells. The list is read only
--                     with AiPlayerbot.DungeonRunInterruptOrder (default 0): the party's kickers are ranked once per
--                     fight and the first alive member of that order whose kick is ready and in reach takes a listed
--                     cast at once; a dead or cooling-down member passes it to the next ready one. A hand-authored
--                     ai_boss_tactic interrupt row for the caster wins over this list.
--
-- The source is the creature scripts of the plan's packs (#23); until that exporter writes this column, a plan owner
-- fills it by hand from the spell ids the creature's script casts. No row is changed here: every plan starts with no
-- list and keeps the old interrupt behaviour.
--
-- Idempotent per column (information_schema + PREPARE runs on MySQL 8 and MariaDB). Never edit this file once applied;
-- add a newer migration.

SET @s := (SELECT IF(COUNT(*) = 0,
  'ALTER TABLE `ai_dungeon_plan` ADD COLUMN `interrupt_spells` varchar(255) NOT NULL DEFAULT '''' AFTER `cc_never`',
  'DO 0')
  FROM information_schema.COLUMNS
  WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'ai_dungeon_plan' AND COLUMN_NAME = 'interrupt_spells');
PREPARE stmt FROM @s;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
