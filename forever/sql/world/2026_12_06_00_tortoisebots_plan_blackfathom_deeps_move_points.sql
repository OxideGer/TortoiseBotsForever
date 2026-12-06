-- blackfathom_deeps: move two swim rows out of the reach of the packs the plan pulls later.
--
-- Leg 2 seq 28 (-714.400 -112.533 -35.698) and leg 2 seq 75 (-788.267 -103.200 -35.698)
-- are plan points inside the deep pool. The live hostile read at each finds units of later
-- pull rows (seq 31/33/35 for the first, leg 3 seq 35/51 for the second) inside their aggro
-- reach plus 8 yd, so a move skip's teleport there is refused and a run pauses at the water's
-- edge. Both points move back along the swim route toward the previous row, in the same water
-- and as close to the old point as the clearance allows:
--   * seq 28 -> -704.014 -88.403 -36.327: 26.3 yd from the old point, 9.5 yd behind step 27
--     on the 26-27 swim line (the 27-28 line has no point clear of 4809); clearances
--     25.1, 37.4, 37.7 and 42.2 yd to 4809, 4827, 4811 and 4810, which need 25, 25, 26 and 26.
--   * seq 75 -> -770.767 -107.873 -35.499: 18.1 yd from the old point on the 74-75 swim
--     line; clearances 30.2 and 27.1 yd to 4813 and 4814, which need 27 and 27.
--
-- Each UPDATE also matches the row's current point (the float columns compared with a small
-- tolerance) and its swim bit, so it moves these two swim points only and leaves a plan
-- without them, or with either row's flag cleared, alone (the module's own Blackfathom plan
-- carries different rows at these seqs).
-- Idempotent: a second run matches nothing.
-- Never edit this file once applied; add a newer migration.

UPDATE `ai_dungeon_step` SET `x` = -704.014, `y` = -88.403, `z` = -36.327
WHERE `plan` = 'blackfathom_deeps' AND `leg` = 2 AND `seq` = 28 AND `kind` = 'move'
  AND ABS(`x` + 714.400) < 0.001 AND ABS(`y` + 112.533) < 0.001 AND ABS(`z` + 35.698) < 0.001
  AND (`flags` & 524288) <> 0;

UPDATE `ai_dungeon_step` SET `x` = -770.767, `y` = -107.873, `z` = -35.499
WHERE `plan` = 'blackfathom_deeps' AND `leg` = 2 AND `seq` = 75 AND `kind` = 'move'
  AND ABS(`x` + 788.267) < 0.001 AND ABS(`y` + 103.200) < 0.001 AND ABS(`z` + 35.698) < 0.001
  AND (`flags` & 524288) <> 0;
