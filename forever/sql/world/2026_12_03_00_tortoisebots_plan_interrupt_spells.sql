-- The run's must-interrupt spell list (TBF #783): `ai_dungeon_plan`.`interrupt_spells`, a comma spell-id list as in
-- `ai_dungeon_step`.`entries` ('' none). Read only with AiPlayerbot.DungeonRunInterruptOrder (default 0) into
-- DungeonPlan::interruptSpells; a hand-authored ai_boss_tactic interrupt row for the caster wins over it.
-- The source is the plan's creature scripts (#23); no row is set here. Idempotent: the ALTER runs only when the
-- column is missing.

SET @tb_plan_table := (SELECT COUNT(*) > 0 FROM information_schema.TABLES
  WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'ai_dungeon_plan');
SET @tb_plan_interrupt := (SELECT COUNT(*) = 0 FROM information_schema.COLUMNS
  WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'ai_dungeon_plan' AND COLUMN_NAME = 'interrupt_spells');

SET @s := IF(@tb_plan_table AND @tb_plan_interrupt,
  'ALTER TABLE `ai_dungeon_plan` ADD COLUMN `interrupt_spells` varchar(255) NOT NULL DEFAULT '''' AFTER `cc_never`',
  'DO 0');
PREPARE stmt FROM @s;
EXECUTE stmt;
DEALLOCATE PREPARE stmt;
