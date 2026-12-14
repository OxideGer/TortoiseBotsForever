-- TortoiseBots on ForeverCore: the language a player chose with `.bot language`, one row per Battle.net account.
--
-- `locale` is the client code (enUS, deDE, ...). No row means `auto`: the server's TortoiseBots.Texts.Localize and the client's
-- language decide. Read once at startup; without this table a choice lasts until the restart.
--
-- Idempotent: CREATE TABLE IF NOT EXISTS, no row is touched.

CREATE TABLE IF NOT EXISTS `tb_language_choice` (
  `bnet_account` int unsigned NOT NULL,
  `locale` char(4) NOT NULL,
  PRIMARY KEY (`bnet_account`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
