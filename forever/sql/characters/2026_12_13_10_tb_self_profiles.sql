-- The profiles of `.bot self profile` (forever/src/host/ext/TbExtSelfProfiles.cpp): up to eight per Battle.net account. Optional:
-- without this table the assistance works and profile commands answer "unavailable". The module reads the table's presence at
-- startup and on a config reload. `features` is the panel's bit mask without the session-only actions.
CREATE TABLE IF NOT EXISTS `tb_self_profiles` (
  `bnet_account` int unsigned NOT NULL,
  `name` varchar(24) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
  `mode` tinyint unsigned NOT NULL DEFAULT 0,
  `role` tinyint unsigned NOT NULL DEFAULT 0,
  `features` int unsigned NOT NULL,
  `updated_at` timestamp NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
  PRIMARY KEY (`bnet_account`, `name`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
