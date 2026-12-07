-- Razorfen Kraul leg 0 (roogug), run steps 25-41 (TBF #1045, dev run rfk-dev-1-2003): plan_clearance's joiner rule found the packs
--   of this stretch standing 12-18 yd from each other, so a pull of one of them brought its neighbour (7 joiner findings in 6 rows). Each such
--   cluster is now ONE pull row that owns every unit that would join, instead of rows that fought in a chain:
--   * group 10 (4442, 4519, 4516 x2) now owns the 4516 20087336 that stood 12.7 yd from its east unit and the 4442 patroller
--     20087345 (lane 800873450) that walks through the camp;
--   * groups 20, 21, 22 (4532, 4518 x2, 4532) are one fight (13-18 yd between them);
--   * group 23 (4440) owns the 4525 20087384 13.7 yd from it (leg 3 pull group 8 keeps its row);
--   * groups 25, 26, 27 (4523 x2, 4442) are one fight; groups 28 and 29 (4442 x2) are one fight and own the 4515 patroller
--     20087379 (lane 800873790, 9.8 yd from them; no row pulled it).
--   * group 17 (row 25, 4512) now owns the 4514 patroller 20087392 of lane 800873920 (a loop through the corridor of rows 25-27, 0-5 yd
--     from all three pulls; no row owned it, so the dev run's party chased the 4514 left alive down the lower floor). No stand pull is
--     possible here: the lane covers the whole corridor, so no stand point is 25 yd from it. Rows 25-27 keep their other columns.
--   Rows 28, 33 (the approach point), group 24 (4623) and group 30 (4442, 4515) are unchanged; rows 28-41 become 28-36, so leg 0 now
--   ends at seq 36. The remaining findings (the 4516 20087363 on lane 800873630, whose
--   owner is leg 1 pull group 39, and the 4442 20087377 on lane 800873770) are pinned with reasons in forever/data/plans/pins-razorfen_kraul.tsv.
-- Not live-checked. The reason the dev run paused at steps 29 and 38 is run-side (a member revived away from the party walks back
--   through the lower floor's packs, TBF #1045 part 2); this migration only removes the rows' own joiners.
-- Idempotent: it deletes leg 0's rows from seq 25 on (units child first) and inserts them again.

START TRANSACTION;
DELETE FROM `ai_dungeon_step_unit` WHERE `plan` = 'razorfen_kraul' AND `leg` = 0 AND `seq` >= 25;
DELETE FROM `ai_dungeon_step` WHERE `plan` = 'razorfen_kraul' AND `leg` = 0 AND `seq` >= 25;
INSERT INTO `ai_dungeon_step` (`plan`, `leg`, `seq`, `kind`, `entry`, `x`, `y`, `z`, `radius`, `item`, `param`, `flags`, `timeout_s`, `entries`, `comment`) VALUES
('razorfen_kraul', 0, 25, 'pull', 0, 2068.100, 1660.410, 61.250, 10.000, 0, 0, 0, 0, '4512,4514', 'pull group 17, with the 4514 patroller of lane 800873920 that walks this whole corridor (no row owned it)'),
('razorfen_kraul', 0, 26, 'pull', 0, 2080.520, 1674.640, 61.270, 10.000, 0, 0, 0, 0, '4514', 'pull group 18'),
('razorfen_kraul', 0, 27, 'pull', 0, 2115.270, 1665.870, 59.480, 10.000, 0, 0, 0, 0, '4511', 'pull group 19'),
('razorfen_kraul', 0, 28, 'move', 0, 2110.000, 1600.000, 82.100, 0.000, 0, 0, 0, 0, '', 'pull group 20 approach'),
('razorfen_kraul', 0, 29, 'pull', 0, 2110.652, 1593.788, 80.859, 27.300, 0, 0, 0, 0, '4442,4519,4516', 'pull group 10, with the 4516 12.7 yd from its east unit and the 4442 patroller (lane 800873450) that walks through the camp: both joined the fight'),
('razorfen_kraul', 0, 30, 'pull', 0, 2136.310, 1619.693, 81.730, 12.400, 0, 0, 0, 0, '4532,4518', 'pull groups 20, 21 and 22 as one fight: the 4532 and the 4518 pair stand 13-18 yd from each other, so each pulled alone brought the rest'),
('razorfen_kraul', 0, 31, 'move', 0, 2110.000, 1600.000, 82.100, 0.000, 0, 0, 0, 0, '', 'pull group 23 approach'),
('razorfen_kraul', 0, 32, 'pull', 0, 2186.460, 1602.410, 80.165, 10.000, 0, 0, 0, 0, '4440,4525', 'pull group 23, with the 4525 13.7 yd from it (leg 3 pull group 8 keeps its row; the pack is cleared by then)'),
('razorfen_kraul', 0, 33, 'pull', 0, 2178.010, 1570.430, 74.940, 13.800, 0, 0, 0, 0, '4623', 'pull group 24'),
('razorfen_kraul', 0, 34, 'pull', 0, 2154.443, 1538.073, 72.639, 14.000, 0, 0, 0, 0, '4523,4442', 'pull groups 25, 26 and 27 as one fight: the two 4523 stand 12 yd apart and the 4442 14 yd from the second'),
('razorfen_kraul', 0, 35, 'pull', 0, 2175.940, 1524.485, 71.400, 17.900, 0, 0, 0, 0, '4442,4515', 'pull groups 28 and 29 as one fight: the two 4442 stand 12.7 yd apart, and the 4515 patroller (lane 800873790) walks 9.8 yd from them (no row owned it)'),
('razorfen_kraul', 0, 36, 'pull', 0, 2193.310, 1500.150, 73.380, 12.200, 0, 0, 0, 0, '4442,4515', 'pull group 30');
INSERT INTO `ai_dungeon_step_unit` (`plan`, `leg`, `seq`, `idx`, `entry`, `x`, `y`, `z`, `role`, `comment`) VALUES
('razorfen_kraul', 0, 25, 0, 4512, 2068.100, 1660.410, 61.255, 'pack', ''),
('razorfen_kraul', 0, 25, 1, 4514, 2065.990, 1657.290, 61.234, 'pack', ''),
('razorfen_kraul', 0, 26, 0, 4514, 2080.520, 1674.640, 61.267, 'pack', ''),
('razorfen_kraul', 0, 27, 0, 4511, 2115.270, 1665.870, 59.484, 'pack', ''),
('razorfen_kraul', 0, 29, 0, 4442, 2101.380, 1594.220, 80.493, 'pack', ''),
('razorfen_kraul', 0, 29, 1, 4516, 2115.270, 1580.910, 81.446, 'pack', ''),
('razorfen_kraul', 0, 29, 2, 4519, 2103.360, 1601.370, 80.879, 'pack', ''),
('razorfen_kraul', 0, 29, 3, 4516, 2107.680, 1609.010, 80.772, 'pack', ''),
('razorfen_kraul', 0, 29, 4, 4516, 2121.330, 1569.750, 80.507, 'pack', ''),
('razorfen_kraul', 0, 29, 5, 4442, 2114.890, 1607.470, 81.059, 'pack', ''),
('razorfen_kraul', 0, 30, 0, 4532, 2138.380, 1630.940, 81.738, 'pack', ''),
('razorfen_kraul', 0, 30, 1, 4518, 2128.070, 1619.580, 81.669, 'pack', ''),
('razorfen_kraul', 0, 30, 2, 4518, 2132.760, 1613.510, 81.836, 'pack', ''),
('razorfen_kraul', 0, 30, 3, 4532, 2146.030, 1614.740, 81.678, 'pack', ''),
('razorfen_kraul', 0, 32, 0, 4440, 2183.110, 1596.420, 79.925, 'pack', ''),
('razorfen_kraul', 0, 32, 1, 4525, 2189.810, 1608.400, 80.404, 'pack', ''),
('razorfen_kraul', 0, 33, 0, 4623, 2174.520, 1571.720, 75.023, 'pack', ''),
('razorfen_kraul', 0, 33, 1, 4623, 2181.490, 1569.140, 74.853, 'pack', ''),
('razorfen_kraul', 0, 34, 0, 4523, 2158.890, 1549.530, 72.016, 'pack', ''),
('razorfen_kraul', 0, 34, 1, 4523, 2152.300, 1539.390, 72.973, 'pack', ''),
('razorfen_kraul', 0, 34, 2, 4442, 2152.140, 1525.300, 72.929, 'pack', ''),
('razorfen_kraul', 0, 35, 0, 4442, 2169.800, 1522.930, 71.291, 'pack', ''),
('razorfen_kraul', 0, 35, 1, 4442, 2182.080, 1526.040, 71.510, 'pack', ''),
('razorfen_kraul', 0, 35, 2, 4515, 2188.080, 1536.190, 72.055, 'pack', ''),
('razorfen_kraul', 0, 36, 0, 4442, 2194.780, 1501.700, 73.330, 'pack', '');
COMMIT;
