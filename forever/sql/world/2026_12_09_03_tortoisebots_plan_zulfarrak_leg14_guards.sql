-- zulfarrak: the stairs-base wait (leg 14) guards three spawns no pull or boss row before it owns, so the test needed an exemption
-- for them (TBF #1054, the #1041 review's downgraded MEDIUM). After #1034 the wait owns only the Witch Doctor spawn 20081543 (the
-- pull at leg 14 seq 2); three more spawns lie in the wait's radius 35 at (1886 1215 9):
--   20081548 Shadowhunter 7246 at 1899.49 1211.08 (random movement, 10.8 yd from Nekrum's spot)
--   20081551 Blood Drinker 5649 at 1885.64 1222.54 (random movement, 15.3 yd)
--   20081546 Witch Doctor 5650 at 1913.50 1199.53 (static, 25.6 yd)
-- In a full run they are pulled at leg 10 seq 22-23 and are dead here; a run begun past leg 10 never meets those rows, and the wait
-- (which never pulls what it guards) then holds the party at the foot of the stairs on them for 180 s. The plan check only passed
-- with an exemption naming them; this migration gives each one an owner of its own before the wait and the exemption goes away.
--
-- Leg 14 is written again with three new pull rows between the #1034 pull and the wait, nearest spawn first from Nekrum's spot; the
-- wait moves from seq 3 to seq 6 with its text unchanged, and seq 0-2 are the rows #1034 wrote, unchanged. Each new row is a plain
-- pull (flags 0, radius 15) with one unit row standing on its spawn. In a full run the pack is dead (a cleared pull: a short walk
-- and back); in a late start it is killed before the wait instead of blocking it.
--
-- Clearance (forever/tools/plan_clearance.py, leg 14, the full plan): the joiner rule finds no unowned living unit within 16.5 yd of
-- the new pulls' units and no walk within 10 yd of a living pack it does not own, in a full run. The neighbours the capture puts close
-- (the Shadowhunter 7247 at 3.7 yd of seq 3, the Witch Doctor 5650 and the Shadowhunter 7246 at 5.7 and 6.9 yd of seq 5) are all
-- owned by leg 10 seq 22-23 in a full run; a late start kills them in these pulls.
--
-- Idempotent: the leg 14 step and unit rows are deleted and written again in one transaction. Only leg 14 is written, keyed by
-- leg/seq, so it merges with the leg 8 pull (TBF #941), the chests (TBF #1008) and the Weegli gossip row (TBF #1018).
-- Never edit this file once applied; add a newer migration.

START TRANSACTION;
DELETE FROM `ai_dungeon_step_unit` WHERE `plan` = 'zulfarrak' AND `leg` = 14;
DELETE FROM `ai_dungeon_step` WHERE `plan` = 'zulfarrak' AND `leg` = 14;
INSERT INTO `ai_dungeon_step` (`plan`, `leg`, `seq`, `kind`, `entry`, `x`, `y`, `z`, `radius`, `item`, `param`, `flags`, `timeout_s`, `entries`, `comment`) VALUES
('zulfarrak', 14, 0, 'move', 0, 1885, 1232, 12.600, 0, 0, 0, 0, 0, '', 'to'),
('zulfarrak', 14, 1, 'boss', 7275, 1889.230, 1207.720, 8.870, 0, 0, 0, 0, 0, '7796', 'boss'),
('zulfarrak', 14, 2, 'pull', 0, 1863.110, 1199.950, 9, 15.000, 0, 0, 0, 0, '5650', 'pull the Witch Doctor spawn 20081543 that the wait below guards: a run begun past leg 10 never pulled it (leg 10 seq 17 does in a full run)'),
('zulfarrak', 14, 3, 'pull', 0, 1899.490, 1211.080, 9, 15.000, 0, 0, 0, 0, '7246', 'own the Shadowhunter spawn 20081548 the wait guards (#1054)'),
('zulfarrak', 14, 4, 'pull', 0, 1885.640, 1222.540, 9.200, 15.000, 0, 0, 0, 0, '5649', 'own the Blood Drinker spawn 20081551 the wait guards (#1054)'),
('zulfarrak', 14, 5, 'pull', 0, 1913.500, 1199.530, 9.100, 15.000, 0, 0, 0, 0, '5650', 'own the Witch Doctor spawn 20081546 the wait guards (#1054)'),
('zulfarrak', 14, 6, 'wait_clear', 0, 1886, 1215, 9, 35, 0, 0, 0, 180, '', 'wait until no hostile: Nekrum and Sezz''ziz are dead but a Sandfury troll of wave 3 still lives at the foot of the stairs: the event (Bly''s menu, Weegli''s door) ends only when every unit of wave 3 is dead.');

INSERT INTO `ai_dungeon_step_unit` (`plan`, `leg`, `seq`, `idx`, `entry`, `x`, `y`, `z`, `role`, `comment`) VALUES
('zulfarrak', 14, 2, 0, 5650, 1863.110, 1199.950, 8.960, 'pack', ''),
('zulfarrak', 14, 3, 0, 7246, 1899.490, 1211.080, 8.961, 'pack', ''),
('zulfarrak', 14, 4, 0, 5649, 1885.640, 1222.540, 9.165, 'pack', ''),
('zulfarrak', 14, 5, 0, 5650, 1913.500, 1199.530, 9.042, 'pack', '');
COMMIT;
