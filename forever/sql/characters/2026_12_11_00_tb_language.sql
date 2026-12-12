-- One explicit chat language per Battle.net account. Auto has no stored row.
CREATE TABLE IF NOT EXISTS `tortoise_bots_language` (
  `bnet` INT UNSIGNED NOT NULL,
  `locale` TINYINT UNSIGNED NOT NULL,
  PRIMARY KEY (`bnet`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
