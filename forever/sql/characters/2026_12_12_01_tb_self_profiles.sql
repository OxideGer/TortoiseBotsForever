-- Optional account presets. Activation is scoped to the logged-in character and never persisted.
CREATE TABLE IF NOT EXISTS `tortoise_bots_self_profiles` (
  `bnet` INT UNSIGNED NOT NULL,
  `profile_name` VARCHAR(24) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
  `feature_mask` INT UNSIGNED NOT NULL,
  `play_role` VARCHAR(8) CHARACTER SET ascii NOT NULL,
  `play_mode` VARCHAR(8) CHARACTER SET ascii NOT NULL,
  PRIMARY KEY (`bnet`, `profile_name`)
) ENGINE=InnoDB;
