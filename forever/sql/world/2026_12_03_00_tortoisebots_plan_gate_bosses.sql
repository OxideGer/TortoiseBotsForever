-- Two bosses whose gate stands outside their own leg: keep them never-skip (262144).
--
-- The loader marks a boss never-skip by itself when a door or object step follows him in
-- his own leg before that leg's next fight step. These two gates lie elsewhere, so the
-- plan data says it:
--
--   molten_core, Baron Geddon 12056 (leg 5): his Rune of Zeth 176952 is opened in leg 7,
--     after Golemagg. The core lets a rune be used only once its boss's encounter reads
--     DONE (classic_instance_molten_core.cpp UpdateRune), so a waived Geddon left alive
--     would stop the run at the rune two legs later.
--   wailing_caverns, Mutanus 3654 (leg 30, the plan's last): a script summons him and his
--     death ends the event. An event that fails to summon him must stay paused for a player
--     to fix, not finish the run with a waiver.
--
-- Idempotent: ORs the bit in only while it is missing, one UPDATE per row.
-- Never edit this file once applied; add a newer migration.

UPDATE `ai_dungeon_step` SET `flags` = `flags` | 262144
WHERE `plan` = 'molten_core' AND `leg` = 5 AND `seq` = 20 AND `kind` = 'boss' AND `entry` = 12056
AND NOT (`flags` & 262144);

UPDATE `ai_dungeon_step` SET `flags` = `flags` | 262144
WHERE `plan` = 'wailing_caverns' AND `leg` = 30 AND `seq` = 0 AND `kind` = 'boss' AND `entry` = 3654
AND NOT (`flags` & 262144);
