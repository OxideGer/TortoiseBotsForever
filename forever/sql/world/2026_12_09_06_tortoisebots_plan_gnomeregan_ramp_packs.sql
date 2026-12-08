-- gnomeregan (map 90), leg 3 thermaplugg_route, TBF #1094 (live run gnome-1083, 2026-12-08, level 32: one wipe on step 167).
--
-- What the live run showed. Step 167 (leg 3 seq 45, the walk from pull group 12's stand at -761 631 -299.9 down the ramp to pull
-- group 13's stand at -748 697 -317.5) drew Dark Iron Agents 6212 and a Mechanized Guardian 6234 mid-walk, with no tank set up:
-- the hunter died at -759.2 652.3 -308.9 and the tank at -746.8 682.7, both on the ramp, then the rest of the party.
--
-- Why. That ramp (the walkable lane of the Arcane Nullifier patrol 800334960, nodes 10 -> 6) runs beside a second, lower ramp
-- (the lane of 800301430: -746.6 623.0 -312.8 -> -739.2 652.6 -321.8 -> -728.9 692.3 -330.8) 11-17 yd to the east and 10-13 yd
-- BELOW it. Six living spawns no row of the plan owns stand on that lower ramp, all random movers (MovementType 1):
--   ramp pack 1 at its top (z -312.7): 6212 20030339, 6212 20031981, 6234 20031987 (the Agent + Mechanized Guardian formation);
--   ramp pack 2 halfway down (z -321.7 .. -325.0): 6212 20030250, 6232 20033460, 6212 20033498.
-- By 3D distance the old walk passes 18.0-20.5 yd from five of them (in reach of a level-32 party); plan_clearance missed them
-- because it judges walks in 2D on one storey (heights within 8 yd), and these stand 10.8-12.5 yd lower.
--
-- The fix: two stand pulls before the walk, from points ON the walk's own route, so the walk goes down a cleared ramp.
--   seq 45/46: stand at pull group 12's stand (-761.000 631.000 -299.949, where the party already stands), pull ramp pack 1
--              (19.3-23.5 yd 3D from the stand);
--   seq 47/48: stand at the ramp lane's node 9 (-757.229 647.800 -307.222, on the walk), pull ramp pack 2 (23.9-30.3 yd 3D).
-- The old seq 45-47 (the walk to pull group 13's stand, pull group 13, pull group 14) move to seq 49-51 unchanged, unit rows too.
-- Joiners (3D, living units the row does not own): ramp pack 1's nearest is 6212 20033493 at 20.6 yd; ramp pack 2's nearest is
-- the idle 6212 trio at -727 650 -309 (20031983 18.8 yd, 20030334 19.1, 20033490 20.3): all past the 16.5 yd joiner reach.
-- Leg 3 goes from 48 to 52 rows (the plan from 176 to 180 steps): old step 167 is now step 171, leg 4 starts at step 174.
--
-- Idempotent: one transaction deletes leg 3's step and unit rows from seq 45 on and writes them again.
-- Never edit this file once applied; add a newer migration.

START TRANSACTION;
DELETE FROM `ai_dungeon_step_unit` WHERE `plan` = 'gnomeregan' AND `leg` = 3 AND `seq` >= 45;
DELETE FROM `ai_dungeon_step` WHERE `plan` = 'gnomeregan' AND `leg` = 3 AND `seq` >= 45;
INSERT INTO `ai_dungeon_step` (`plan`, `leg`, `seq`, `kind`, `entry`, `x`, `y`, `z`, `radius`, `item`, `param`, `flags`, `timeout_s`, `entries`, `comment`) VALUES
('gnomeregan', 3, 45, 'move', 0, -761.000, 631.000, -299.949, 0, 0, 0, 0, 0, '', 'ramp pack 1 approach (back-off stand: the party waits here, the pack walks up to it; TBF #1094)'),
('gnomeregan', 3, 46, 'pull', 0, -745.514, 624.375, -312.699, 10.000, 0, 0, 8192, 0, '6212,6234', 'ramp pack 1 (lower ramp top, 12.7 yd below the stand); stand pull'),
('gnomeregan', 3, 47, 'move', 0, -757.229, 647.800, -307.222, 0, 0, 0, 0, 0, '', 'ramp pack 2 approach (back-off stand on the walk down: the party waits here, the pack walks up to it; TBF #1094)'),
('gnomeregan', 3, 48, 'pull', 0, -738.655, 659.813, -323.395, 10.000, 0, 0, 8192, 0, '6212,6232', 'ramp pack 2 (halfway down the lower ramp); stand pull'),
('gnomeregan', 3, 49, 'move', 0, -748.000, 697.000, -317.468, 0, 0, 0, 0, 0, '', 'pull group 13 approach (back-off stand: the party waits here, the pack walks up to it)'),
('gnomeregan', 3, 50, 'pull', 0, -734.650, 709.460, -317.980, 15.700, 0, 0, 8192, 0, '6212,6232', 'pull group 13; stand pull'),
('gnomeregan', 3, 51, 'pull', 0, -691.750, 720.440, -317.980, 10.000, 0, 0, 0, 0, '6234', 'pull group 14');
INSERT INTO `ai_dungeon_step_unit` (`plan`, `leg`, `seq`, `idx`, `entry`, `x`, `y`, `z`, `role`, `comment`) VALUES
('gnomeregan', 3, 46, 0, 6212, -743.108, 622.601, -312.699, 'pack', ''),
('gnomeregan', 3, 46, 1, 6212, -748.046, 624.546, -312.699, 'pack', ''),
('gnomeregan', 3, 46, 2, 6234, -745.388, 625.978, -312.699, 'pack', ''),
('gnomeregan', 3, 48, 0, 6212, -739.926, 655.718, -321.699, 'pack', ''),
('gnomeregan', 3, 48, 1, 6232, -737.309, 659.800, -323.456, 'pack', ''),
('gnomeregan', 3, 48, 2, 6212, -738.731, 663.921, -325.031, 'pack', ''),
('gnomeregan', 3, 50, 0, 6212, -731.227, 710.280, -317.977, 'pack', ''),
('gnomeregan', 3, 50, 1, 6212, -733.927, 709.049, -317.977, 'pack', ''),
('gnomeregan', 3, 50, 2, 6212, -735.093, 713.300, -317.977, 'pack', ''),
('gnomeregan', 3, 50, 3, 6232, -721.026, 703.277, -330.699, 'pack', ''),
('gnomeregan', 3, 51, 0, 6234, -687.447, 719.957, -317.977, 'pack', ''),
('gnomeregan', 3, 51, 1, 6234, -696.054, 720.927, -317.977, 'pack', '');
COMMIT;
