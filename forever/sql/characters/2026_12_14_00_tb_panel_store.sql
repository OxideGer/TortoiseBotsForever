-- Notes of the older control panels per character (forever/src/host/ext/TbExtLegacyTeam.cpp): the saved companions, their roles, the
-- gear of the next one and the boss plans. Optional: the module creates the table itself when it may; without it these notes last
-- until the next restart only.
CREATE TABLE IF NOT EXISTS `tb_panel_store` (
  `owner` bigint unsigned NOT NULL,
  `kind` varchar(12) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
  `name` varchar(32) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
  `value` varchar(120) CHARACTER SET ascii COLLATE ascii_bin NOT NULL DEFAULT '',
  PRIMARY KEY (`owner`, `kind`, `name`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
