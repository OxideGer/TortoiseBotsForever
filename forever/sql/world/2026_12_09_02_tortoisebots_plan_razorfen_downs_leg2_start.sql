-- razorfen_downs: the first move of leg 2 (Amnennar's leg) is on the navmesh (TBF #1056, the rfd-2 live run, a test server,
-- 2026-12-08).
--
-- The run finished leg 1 (Glutton dead, no stall at step 94) and stopped at step 212, leg 2 seq 0: "stall:partial: 9 partial
-- routes toward 2301.9 933.7 25.6 without closing in 5.0 yd", three times, the whole party standing together near
-- (2334 978 28). The point (2301.880 933.651 25.604) is not on the walkable mesh of map 129 (ForeverCore v16 tiles, offline
-- probe): the mesh around it is the floor 40 yd higher (z 61 to 76, the upper hall's ramp), and the nearest mesh point to the
-- row is (2301.9 933.7 68.1), 42.5 yd above it. The walk from the party's spot to it is a partial path that ends on that ramp
-- at (2322.98 932.77 42.4), 27 yd from the point, so every route loops. The ground floor next to the point is on the mesh
-- only from x 2310 east (z 27 to 29).
--
-- The move is now (2321.760 942.990 29.100), a point of the ground floor mesh (0.0 yd off it), the nearest of the ground
-- floor to the old point (about 20 yd east and 9 north of it), 18 yd from the nearest spawn (a 7344) of the group the next row
-- pulls (the pull of group 1 stands at (2323.28 969.02 26.74)). Every hop is a complete path: leg 1's boss spot (2468.71
-- 1006.83 23.76) to it (213 yd), the party's spot at the stall (2334 978 28) to it (38 yd), it to the pull of group 1 (26 yd)
-- and to leg 2 seq 2 (2341.066 950.667 29.693, 21 yd). The leg's other rows, pull and boss rows included, are
-- unchanged; forever/data/razorfen-downs-mesh-points.tsv lists every move row of the plan with its mesh distance.
--
-- Idempotent: one UPDATE of the plan's own row.
-- Never edit this file once applied; add a newer migration.

UPDATE `ai_dungeon_step` SET `x` = 2321.760, `y` = 942.990, `z` = 29.100,
`comment` = 'to: on the ground floor mesh (the old point 2301.88 933.65 25.6 was 42 yd under the upper hall ramp: partial paths, stall)'
WHERE `plan` = 'razorfen_downs' AND `leg` = 2 AND `seq` = 0 AND `kind` = 'move';
