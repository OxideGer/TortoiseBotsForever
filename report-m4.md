# feat/parity-verified-4 — integration report

Branch `feat/parity-verified-4`, started at `origin/dev` (`5a06dbe34`, PR #643), nine ticket branches
merged with `git merge --no-ff --no-edit` in the requested order. Not pushed. No cmake, ninja, module
build/link or realm was run.

| # | Branch | Merge commit | Conflicted files |
|:-:|:---|:---|:---|
| 1 | `docs/588-travel-docs` | `fa3c015eb` | — |
| 2 | `docs/628-bot-invite-docs` | `992ca00f9` | — |
| 3 | `feat/586-summoning` | `63d8d3a07` | `docs/developers/host-api.md`, `docs/server/config-keys.md`, `forever/conf/aiplayerbot.conf.dist`, `forever/src/TbBotSession.h` |
| 4 | `feat/612-guild-bank-withdraw` | `2607e1a89` | `docs/server/config-keys.md`, `forever/conf/aiplayerbot.conf.dist` |
| 5 | `feat/619-keep-item` | `413850314` | `forever/src/slice/SliceAiObjectContext.cpp`, `forever/tools/slice_gen_context.py` |
| 6 | `feat/623-outfit-destroy` | `aa8de7aae` | `docs/play/commands/whispers.md`, `forever/SLICE-W4.txt`, `forever/src/slice/SliceAiObjectContext.cpp`, `forever/tools/slice_gen_context.py`, plus the two generated files |
| 7 | `feat/624-rogue-lockbox` | `b0d8baf98` | — |
| 8 | `feat/629-role-spec-talents` | `e1911c6dc` | `docs/play/commands/README.md`, `docs/play/commands/roster-and-hiring.md` (2 blocks), `docs/play/commands/whispers.md`, `forever/SLICE-W4.txt`, `forever/src/slice/SliceAiObjectContext.cpp`, `forever/tools/slice_gen_context.py` |
| 9 | `fix/616-guild-safety-gate` | `9645f4175` | `docs/developers/guild-supply.md` (2 blocks), `forever/src/TbScripts.cpp`, `forever/src/host/TbHostGuildOrderAccess.h` |
| — | build/test fixes carried from batch 6 | `a1458f95b`, `1e2c77d80`, `972762403` | — |

Baseline for every resolution was `feat/parity-batch-6` (read-only; it branches from the same dev and holds all
nine tickets together with the rest of the parity backlog). For a conflicted file the batch-6 version of the hunk
was the starting point; anything that belongs to a ticket outside this list was dropped. `SliceAiObjectContext.cpp`,
`docs/server/config-keys.md` and `forever/conf/aiplayerbot.conf.dist` are generated and were rewritten after each
merge instead of hand-merged.

## Per-merge conflict resolution

**1. `docs/588-travel-docs`** — auto-merge; docs and unported-feature descriptions only (`ai/playerbot/UnportedFeatures.h`,
`docs/play/features.md`, `docs/world/living-world.md`, `forever/docs/UNPORTED.md`, `test_help_filters_wiring.py`).

**2. `docs/628-bot-invite-docs`** — auto-merge.

**3. `feat/586-summoning`**
- `forever/src/TbBotSession.h`: kept both sides — dev's `SetCharterOfferSink` / `CharterOfferSink` (the charter
  offer answer already on dev) and the branch's `SetSummonSink` / `TakeSummonRequest` / `TakeGroupInvite`. The
  members (`_summonSink`, `_summonLock`, `_hasGroupInvite`, `_summoner`) arrived by auto-merge. The comment says
  `SMSG_PARTY_INVITE`, which is the opcode this core sends (the branch's `SMSG_GROUP_INVITE` was wrong; see the
  build-fix commit).
- `docs/developers/host-api.md`: kept dev's inbound-packet row (charter-sign proof, `TbHostCharterSign`) and
  inserted the branch's summon clause with `SMSG_PARTY_INVITE`; the branch's older guild-offer wording was not
  used. The `Summons` table row's opcode was corrected the same way.
- `docs/server/config-keys.md`, `forever/conf/aiplayerbot.conf.dist`: generated; the branch's copy seeded the
  merge, then `python3 forever/tools/gen_aiplayerbot_conf.py` rewrote both (717 keys, 592 wired).
- `forever/src/host/TbEngineBrain.cpp` came in auto-merged with the branch's `AnchorBotAt`; its
  `MotionMaster::Clear(false)` (which binds the movement-slot overload) and the two `Player::IsTaxiFlying()` calls
  in the summon service do not exist on this core, and `TbBotSession.cpp` compared against `SMSG_GROUP_INVITE`.
  Carried from batch-6 commit `1da3d7cae`; committed as `a1458f95b` after the merge.

**4. `feat/612-guild-bank-withdraw`** — only the two generated files conflicted; regenerated (592 wired keys).

**5. `feat/619-keep-item`**
- `forever/tools/slice_gen_context.py`: kept dev's `WORLDBUFF_KEYS` and added the ticket's `KEEP_KEYS`, both in
  `KEYS`.
- `forever/src/slice/SliceAiObjectContext.cpp`: generated; rerunning the generator produced 102 strategies / 258
  actions / 282 triggers / 277 values (batch-6's own values, minus every excluded key group).

**6. `feat/623-outfit-destroy`**
- `forever/tools/slice_gen_context.py`: kept `KEEP_KEYS` and added `GEAR_WORDS_KEYS`; one `KEYS` join listing only
  dev's groups plus `KEEP_KEYS` / `GEAR_WORDS_KEYS` / `TALENTS_KEYS` (no batch-6 group of an excluded ticket).
- `forever/SLICE-W4.txt`: both sides — dev's `CastCustomSpellAction.cpp` / `WanderStrategy.cpp` /
  `WorldBuffAction.cpp` entries and the ticket's `OutfitAction.cpp` + `OutfitListValue.cpp`.
- `docs/play/commands/whispers.md`: kept dev's owner-tier row and added `destroy` / `outfit`; added the ticket's
  inventory rows above the existing `keep` row (batch-6 order). The ticket's version added `outfit` and `keep` to
  the "not answered here" paragraph — `outfit` is answered by this merge, `keep` was already answered on dev, so
  neither was carried; the rest of dev's list stands.
- `forever/src/slice/SliceAiObjectContext.cpp`: generated (262 / 287 / 278).
- Generated config files regenerated.

**7. `feat/624-rogue-lockbox`** — auto-merge.

**8. `feat/629-role-spec-talents`**
- `forever/tools/slice_gen_context.py`: added `TALENTS_KEYS` beside the existing groups.
- `forever/SLICE-W4.txt`: dev's world-buff entry plus the ticket's `ChangeTalentsAction.cpp`.
- `docs/play/commands/README.md`: kept dev's fuller `.bot maintenance` description and added the ticket's
  `.bot role` / `.bot talents` rows.
- `docs/play/commands/roster-and-hiring.md`: same maintenance choice plus the two new rows; in "Not on ForeverCore
  Yet" dropped `.bot role` spec ids (now ported) and the branch's older `.bot invite` / wording.
- `docs/play/commands/whispers.md`: dropped `talents` from the not-answered list (now answered); the branch's
  `outfit` / `keep` additions were not taken (both answered here).
- `forever/src/slice/SliceAiObjectContext.cpp`: generated (102 / 262 / 287 / 278); generated config files
  regenerated.

**9. `fix/616-guild-safety-gate`**
- `forever/src/host/TbHostGuildOrderAccess.h`: both sides — dev's `OpenBotBankTabForNextStart` and the ticket's
  management-gate declarations (`BotRankBlocksManagement`, `RefreshBotRankManagement`,
  `LoadBotRankManagementAtStartup`, `ForgetBotRankManagement`, `AddScripts`).
- `forever/src/TbScripts.cpp`: both startup calls, the bank-tab pass then the management-gate warm-up.
- `docs/developers/guild-supply.md`: kept dev's bot-rank bank-tab paragraph and `IsOrderBot` paragraph, then the
  ticket's **Management gate** bullet; its "the server does not open bank tabs" sentence and its version of
  `IsOrderBot` (with the "no management gate" claim) were not used because dev has both the bank-tab grant and
  the gate. In "Not in this build" kept dev's list without "guild bank item withdrawals" (ticket 612 ports them)
  and added the ticket's `guild manage nearby` paragraph.

## Files where excluded-ticket hunks were removed

- `docs/play/commands/whispers.md` — the branches' stale "not answered" lists (`outfit`, `keep`) and the `talents`
  entry, and the branch's older owner-tier wording; no batch-6 ticket's word was introduced.
- `docs/play/commands/roster-and-hiring.md` — `.bot invite` / `.bot role` spec ids wording from the branches.
- `docs/play/commands/README.md` — kept dev's maintenance row over the branch's shorter one.
- `docs/developers/host-api.md` — kept dev's guild-offer/charter-sign paragraph over the branch's older one.
- `docs/developers/guild-supply.md` — dropped "guild bank item withdrawals" from the not-built list (612 ports it)
  and kept dev's bank-tab paragraph over the branch's "no bank tabs" one.
- `forever/tools/slice_gen_context.py` — only dev's key groups plus `KEEP_KEYS`, `GEAR_WORDS_KEYS`,
  `TALENTS_KEYS`; every other batch-6 group (`REAGENT_KEYS`, `FREE_SOCIAL_KEYS`, `WHISPER_KEYS`, `PAYOUT_KEYS`,
  `CRAFT_HIRE_KEYS`, `RPG_TOWN_KEYS`, `TOGGLE_KEYS`, `GEAR_PROGRESSION_KEYS`, …) is absent.
- `forever/SLICE-W4.txt`, `forever/src/slice/SliceAiObjectContext.cpp`, `docs/server/config-keys.md`,
  `forever/conf/aiplayerbot.conf.dist` — only the nine tickets' files/keys (regenerated where generated).
- `forever/src/TbBotSession.h`, `forever/src/TbScripts.cpp`,
  `forever/src/host/TbHostGuildOrderAccess.h` — only the two sides' declarations, nothing from another ticket.

No new file or `#include` of an excluded ticket is left in the tree: the 255 files that batch-6 adds and this
branch does not were each grepped for a reference (0 hits), and the 34 files this branch adds all belong to the
nine tickets.

## Batch-6 build/test fixes carried over

| Batch-6 commit | What it fixed | Here |
|:---|:---|:---|
| `1da3d7cae` (summon part only) | `SMSG_PARTY_INVITE` instead of `SMSG_GROUP_INVITE`; `Player::IsInFlight()` instead of the missing `IsTaxiFlying()`; `MotionMaster::Clear()` instead of `Clear(false)` | `a1458f95b` |
| `d9c65f8b4` shape | run-knob `file:line` citations moved with `PlayerbotAI.cpp` (the claim gate added lines above them) | `1e2c77d80`, by `python3 forever/tools/test_run_knobs.py --fix` (the four rows point at this tree's lines, not batch-6's) |
| `0ab315c66` | `strategy/IterateItemsMask.h` had no include guard, so `KeepItemAction.cpp` defined the enum twice | `972762403` |

The other batch-6 repair commits (`dc7e20db3`, `210570bca`, `d02d38a81`, `87794c8d4`, `2adeb4690`, `513b1ad77`)
touch only files or symbols of tickets outside this list (camps, run-given items, sub-orders, has-reagents, the
hire-raid class name, the bank words, the whisper vocabulary); none applies here.

## Gates (final tree, `972762403`)

| Gate | Result |
|:---|:---|
| `python3 forever/tools/slice_gen_context.py --check` | OK — `SliceAiObjectContext.cpp` up to date (102 / 262 / 287 / 278) |
| `python3 forever/tools/gen_aiplayerbot_conf.py --check` | OK — 717 keys, 592 wired, 125 not wired |
| `python3 forever/tools/slice_registry_check.py --quiet` | OK — (a)=0, (b)=234 |
| `python3 tools/verify_okf.py` | PASSED (72 nodes) |
| `python3 tools/verify_command_docs.py` | OK — all 60 `.bot` verbs documented |
| `python3 forever/tools/test_run_knobs.py` | OK (109 keys, 48 read) |
| `python3 -m unittest discover -s tools -p 'test_*.py'` | OK — 938 tests, 68 skipped |
| `nice -n 19 python3 forever/tools/run_tools_tests.py --no-rerun` | 239 files: 237 passed, 2 failed — `test_bot_texts_sql.py` and `test_wl4_wiring.py`, both also fail on `origin/dev` (`5a06dbe34`, checked in a throwaway worktree) |
| `git diff --check origin/dev..HEAD` | clean |

## `-fsyntax-only` (builder image `forever-builder:local`, this worktree rsynced to the module path)

Flags are the module target's `DEFINES` / `FLAGS` / `INCLUDES` from `forever-local/build/build.ninja` (`-std=c++20`,
`-DTORTOISEBOTS_SLICE1=1`) and `forever-local/build-off/build.ninja` for OFF (no slice define).

**Slice ON, every merged TU (31):** `ai/playerbot/PlayerbotAI.cpp`, `strategy/actions/ChangeTalentsAction.cpp`,
`DestroyItemAction.cpp`, `EquipAction.cpp`, `KeepItemAction.cpp`, `OutfitAction.cpp`, `QuestRewardActions.cpp`,
`strategy/generic/ChatCommandHandlerStrategy.cpp`, `strategy/values/OutfitListValue.cpp`, `TbBotMgr.cpp`,
`TbBotSession.cpp`, `TbScripts.cpp`, `host/TbAddonTrade.cpp`, `host/TbAddonVerbs.cpp`, `host/TbAutoTools.cpp`,
`host/TbEngineBrain.cpp`, `host/TbH4.cpp`, `host/TbHostGuild.cpp`, `host/TbHostGuildJoin.cpp`,
`host/TbHostGuildOrderAccess.cpp`, `host/TbHostGuildOrders.cpp`, `host/TbHostOwnership.cpp`,
`host/TbHostProfession.cpp`, `host/TbHostSummon.cpp`, `host/TbHostSummonFlow.cpp`, `host/TbHostThievery.cpp`,
`host/TbOrders.cpp`, `host/TbTalents.cpp`, `host/player/TbPlayerCmd.cpp`, `slice/SliceAiObjectContext.cpp`,
`slice/SliceLinkStubs.cpp` — all clean after the `IterateItemsMask.h` guard; the only initial failure was
`KeepItemAction.cpp`'s duplicate enum.

**Slice ON, header coverage** (TUs that include a changed header and are not themselves merged):
`AcceptQuestAction.cpp`, `AddLootAction.cpp`, `ChatShortcutActions.cpp`, `MailAction.cpp`, `TbDashboard.cpp`,
`TbAddonOrders.cpp`, `TbHostGuildOrderRead/Queues/Skin/Enchant/Reassign/Disenchant/Gold/BankerLeg.cpp`,
`TbHostProfessionUpkeep.cpp`, `TbHostAltGuild.cpp`, `SliceChatFilters.cpp`, `SliceGuildOrderHeaders.cpp`,
`SliceAiFactory.cpp`, `TbHostAltLevelZone.cpp`, `TbPartyState.cpp`, `TbHostRaidTactics.cpp`, `TbReadyCheck.cpp`,
`TbChatIn.cpp`, `TbPoolSpawn.cpp`, `TbPoolLineage.cpp` — all clean.

**Slice OFF, always-built merged TUs:** `TbBotMgr.cpp`, `TbBotSession.cpp`, `TbScripts.cpp`, `TbAddonTrade.cpp`,
`TbAddonVerbs.cpp`, `TbAutoTools.cpp`, `TbEngineBrain.cpp`, `TbH4.cpp`, `TbTalents.cpp`, `TbPlayerCmd.cpp` — all
clean. (`host/TbHost*`, `host/TbOrders.cpp`, `slice/*` and the `SLICE-W4.txt` `ai/*` units are ON-only by
`CMakeLists.txt`.)

The standalone `tools/test_*.cpp` and `forever/tools/test_*.cpp` of the tickets compile and run inside
`run_tools_tests.py`, which is green.

## Not run / open issues

- No link and no runtime: duplicate/undefined-symbol risk is argued from single-TU syntax checks only. The shared
  symbols (`PlayerConvenience::Request*` in `TbHostSummon.cpp`, `tbhost::guild::WithdrawItem` in `TbHostGuild.cpp`,
  the slice creators) are defined once; nothing was linked.
- The intermediate merge commit `63d8d3a07` still holds the branch's `IsTaxiFlying` / `SMSG_GROUP_INVITE` text; the
  fix lands in `a1458f95b` immediately after. The final tree is the one checked.
- `test_bot_texts_sql.py` (stale generated bot-text SQL) and `test_wl4_wiring.py`'s slice-list order stay red
  exactly as on dev; no ticket in this list owns either.
- Live recipes stay in the nine ticket reports (summon/invite acceptance, guild-bank withdrawal rights,
  `keep`/`outfit`/`destroy`/`reward`, lockbox trade window, `.bot role`/`.bot talents`, the mixed-guild roster
  refusal); nothing was observed on a realm here.
