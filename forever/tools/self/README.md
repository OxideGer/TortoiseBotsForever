# Testing self control and the lazy key

The unit tests use Catch2 3 and C++20. With the Catch2 development package installed, run from the module root:

~~~sh
cmake -S forever/tools/self -B build/self
cmake --build build/self --config Release
ctest --test-dir build/self -C Release --output-on-failure
~~~

The tests cover class decisions, recovery after refusals, role validation, feature isolation, automatic combat gates, healing filters and message placeholders across all eleven client languages. They do not exercise a session, real spell data, motion, item use or the server clock.

## Server checks

1. With both switches at their defaults, check that neither command performs an action. Repeat with player commands disabled.
2. Enable only `TortoiseBots.Player.LazyKey`. Use `.bot lazy` as each Classic class. Verify one global-cooldown action at most per press, real resource costs, cooldowns, range and line of sight. Check a healer with wounded players and pets in two raid subgroups. Verify a warlock without shards can still continue attacking.
3. Enable only `TortoiseBots.Player.SelfControl`. Try `.bot self on`, select an unengaged enemy and check that the character never starts the fight. Start combat manually. Check that manual casts finish uninterrupted and a passive pet remains passive.
4. Toggle each switch listed by `.bot self status` with `.bot self set <feature> off`. Disabled actions should no longer be started. Existing auto-attacks, queued spells, auras and independent pet behaviour are not cancelled. With healing filters active, group spells that might reach excluded players are skipped.
5. Confirm `.bot self off` stops the automatic presses. Log out while enabled, log back in and verify off with default options. Confirm the player is counted as human in a mixed group throughout. No movement, profile persistence, autonomous travel or inventory management is enabled by this combat helper.
6. Change the account language with .bot language, then check .bot self status and a lazy-key error. Confirm command tokens remain usable, the spell name follows the selected locale when present, and missing translations fall back to English. Repeat with localization disabled.

## Provenance

These changes adapt the following [OxideGer/ForeverCore-latest](https://github.com/OxideGer/ForeverCore-latest) revisions.

| Reference | Commit | Use |
| --- | --- | --- |
| archive/lazy-key-smart | ebbe5b12297aa22f08b009195f21604b7a170436 | Weaves, refusal window, rank choice, group healing and class rules |
| archive/lazy-key-all-classes | 93727f171c8609c43c0740f184af1f09c311837d | Merged source for Combat/Lazy*, Session/Lazy* and corresponding tests, including smart rules |
| feature/selfcontrol | f93319d5681d308c9d113195fc93962dc6a2a995 | Reference for roles, combat switches and treating the connected player as human |

The adapter uses TortoiseBots spell chains and talent tabs. No PlayerbotV2 manager, fake session or extra core API is installed. The existing AiPlayerbot.SelfBotLevel setting governs free alt account handling, separate from these player commands.

The donor [module notice](../../src/host/player/self/NOTICE-PlayerbotV2.md) and [licence text](../../src/host/player/self/COPYING-PlayerbotV2) are preserved with the adapted files. The original test headers remain in place. The notice identifies Karrz1’s own WoW Forever additions as GPL-2.0-or-later, with distinct terms for prior work. Confirm the contributor grant for the additional fork changes before redistribution.
