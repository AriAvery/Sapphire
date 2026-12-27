# Project-wide follow-up on the 3.3 captures

19 December 2026 · [Original audit](../capture-audit.md) · [NPC timing data](npc-timing.csv) · [Packet inventory](packets.csv)

## Implementation status

The numbered findings below describe the code **before** the changes. The regression tests exercise the offline server. Client display and playback still need a live check.

| Area | Changes and evidence | Remaining checks |
| --- | --- | --- |
| Event orders | Sapphire answers the recorded shared duty and guildhest orders separately from director initialization. The 3.3 GatheringPoint row is 20 bytes. Its count byte matched all 387 gathering replies, including the five four-attempt nodes. | Check join in progress, scene skips and repeated mining requests in the client. |
| Transfers | WarpStart uses territory types. Internal routing retains the instance GUID. In all 15 MoveTerritory samples the tagged territory and zone fields matched the subsequent InitZone. The packet now uses separate 16-bit territory, zone and world fields. Town transfers and ordinary teleports use distinct modes. | The exit rule is inferred. Early duty and failed battle exits use zero. Completed quest battles use the tagged destination seen in 11 samples, except battle 56 returning to territory 153. That recording used zero. The later Sohm Al duty used a tagged destination outside ARR. |
| Journal | Completion queues slot clear, completion flag and tracking in order. Progress avoids extra tracker updates. A sixth acceptance displaces the oldest visible entry and removing a visible quest restores the most recently displaced one. Notices and resumes use the smallest fitting packet. | The replacement policy follows one clip. The first ten bytes still store the visible slots. Displaced slots now follow them in the same blob, oldest first. Loads discard inactive or duplicate entries and preserve manual untracking. |
| Combat | NPC casts longer than 300 ms advertise 300 ms less than their server duration. [NpcTiming.h](../../src/world/Action/NpcTiming.h) uses the rounded median for 30 actions with at least 30 samples and 11 scheduled skills with at least ten samples and a p90 minus p10 spread up to 250 ms. Ten additional early actions use six to nine samples with a spread of at most 100 ms. Other actions retain 300 ms. Transfers, encounter rebinds and target deaths invalidate queued hits. Effects resolve independently of observer count and the four status slots in the packet. | The delay affects HP and status changes. Packet timing provides an estimate of the impact time. Check movement, interruption and wipe recovery in combat. |
| Party | Positions refresh every five seconds in party order for the same instance. Rankings include existing zero-enmity entries. Rankings and attacker percentages refresh independently, including clears. | Verify map markers on moving floors and enmity display during target changes. |
| Merchants | Opening records are oldest first. Sale and buyback updates are newest first. The server interprets the requested index using the last list sent. Tests use bat fangs and distilled water from different merchants. | The buyback index interpretation needs a live repurchase. Word 38 remains unassigned. |

### Gearsets and Pugilist attacks

In `after_login_job_change.xml` and `central_shroud_idling.xml`, the 14-slot gearset request (0x1AF) identifies an empty slot with storage 9999 and index -1. The server acknowledges the set number with self control 0x321. Move and swap operations (0x1B2) share a separate sequence with the final 0x1B1 batch. Operation type 0x13 counts the batch itself. `InventoryTests.cpp` checks this with an occupied off-hand, two rings and a full ring tab.

Pugilist spawns (0x190) include both weapon models even when the off-hand inventory slot is empty. Weathered Hora uses model triples (301, 9, 1) and (351, 9, 1). In the 3.3 single-target results (0x146), 21 damaging Bootshines, seven True Strikes and eight Snap Punches carry damage type 3 and element 7. The weapon supplies the type when the Action sheet specifies -1. The tests check these fields and the order of the hit and form effects after changing sets and loading the inventory again.

### Dungeon kill XP

[Patch 2.1](https://na.finalfantasyxiv.com/lodestone/topics/detail/03843d6bf7ba69adc37d7955ff7af43f3c43828a) raised dungeon enemy XP. [Patch 3.1](https://na.finalfantasyxiv.com/lodestone/topics/detail/903444f2b2789767bba60554a1ad32e90623d123) raised the five Heavensward leveling dungeons and added enemy XP to level 50 dungeons. The notes give no per-enemy formula.

The 3.3 client has 36 dungeon records with a positive `InstanceContent.Reward.TotalExp`. For ordinary enemies, [the recorded awards](actors.csv) suggest a per-kill share of that total. Divide the earned amount by one plus the recorded bonus to estimate base XP.

| Dungeon | Ordinary kills | Recorded XP | Estimated base | Sheet total | Share |
| --- | ---: | --- | ---: | ---: | ---: |
| Tam-Tara Deepcroft | 50 | 1,041 at +170% | 386 | 32,156 | 1.20% |
| Sohm Al | 15 | 3,994 at +50%, 4,528 at +70% or 4,795 at +80% | 2,663 | 241,920 | 1.10% |

[MonsterRewards.h](../../src/xiv_offline/MonsterRewards.h) uses 1.2% through level 50 and 1.1% above, rounded to the nearest point. These are estimates for ordinary enemies without individual data. The total is a reference for sizing each kill. Route length, optional packs and boss rewards vary, so a clear can earn a different amount.

| Ordinary enemy | Level | Field XP | Dungeon XP | At 200% before bonuses |
| --- | ---: | ---: | ---: | ---: |
| Copperbell Mines | 17 | 130 | 476 | 952 |
| The Stone Vigil | 41 | 250 | 1,330 | 2,660 |
| The Aurum Vale | 47 | 280 | 1,584 | 3,168 |
| The Aery | 55 | 420 | 3,548 | 7,096 |
| The Vault | 57 | 480 | 4,562 | 9,124 |

Existing Sastasha, Tam-Tara, Sohm Al and quest battle overrides take precedence. Timeline adds, attached parts, scenery, hazards and repeatable shade seekers keep their prior fallback. Only a matching dungeon territory with a positive total can supply the estimate. The kill rate applies once before player bonuses. First-clear rewards remain separate.

### Dungeon boss XP

[DungeonBossExp.h](../../src/xiv_offline/DungeonBossExp.h) identifies 99 boss targets in 31 implemented routes by territory and layout. The three extra Sohm Al layouts match recorded versions of the same bosses. A match replaces the ordinary kill amount before the configured rate, chain and player bonuses. Clearing the duty pays no second boss award.

[Patch 3.0](https://na.finalfantasyxiv.com/lodestone/topics/detail/8fe819184fa9f441fe018c134584e3bd75a7a4d1) moved a larger share to bosses in Qarn, Cutter's Cry, Stone Vigil, Dzemael Darkhold and Aurum Vale. [Patch 3.1](https://na.finalfantasyxiv.com/lodestone/topics/detail/903444f2b2789767bba60554a1ad32e90623d123) increased Heavensward leveling rewards. Avoid using modern boss amounts for this client. [Patch 6.0](https://na.finalfantasyxiv.com/lodestone/topics/detail/66a742165e9415790247c1a1f7d909abf5becb5c) transferred ordinary enemy XP to bosses.

| Recorded kill | Award | Player bonus | Base XP used |
| --- | ---: | ---: | ---: |
| Denn the Orcatoothed | 7,332 | 120% | 3,333 |
| Galvanth the Dominator | 5,449 | 135% | 2,319 |
| Raskovnik | 45,170 | 50% | 30,113 |
| Myath | 69,960 | 50% | 46,640 |
| Tioman | 124,737 | 50% | 83,158 |

These are rounded estimates from [source-linked awards](actors.csv). Chopper's 1,111 is less certain. His coffer appeared near a 2,444 award at +120% in a partial recording. The boss spawn was outside the clip.

For missing captures, use the following estimates for this build. The percentages are local tuning choices. They do not establish an official formula or guarantee an exact full-clear total.

- Early ARR uses roughly 3.6%, 6% and 10.8% of the duty total, anchored to Chopper and Denn. Haukke splits the middle reward between the Steward and Jester. Brayflox adds an intermediate 4.8% fight.
- The five redistributed dungeons and most level 50 routes use 6%, 9% and 15%. Four-fight level 50 routes use 6%, 8%, 10% and 15%. The Praetorium uses 6%, 8%, 10%, 10%, 15% and 20%.
- The Vault uses 48,206, 74,250 and 128,851 from the three nonzero, unlabeled reward fields in the 3.3 duty row. Their sizes and ordering resemble Sohm Al's shares. The Aery uses 105,867 from its corresponding field for Nidhogg and scales the first two Sohm Al awards by the ratio of duty totals (4/3). The field assignments are provisional.

Verify Captain Madison at both retreats. Only a successful escape awards XP to participating players and a reset pays nothing. In Copperbell, Kottos enters as the last wave. Ichorous Ire pays when the last fragment dies, including when a larger piece survives an earlier blast. In Brayflox, the retreating dragon at Hellbender has a different layout from the final Aiatar fight.

### Monster EXP chain evidence

The 63 recorded self controls with category 12 (ExpChainMsg) precede the EXP award. The first two arguments occur in five pairs.

| Chain | Timer field | Samples |
| --- | --- | --- |
| 0 | 10000 | 23 |
| 1 | 8000 | 19 |
| 2 | 6000 | 12 |
| 3 | 4000 | 5 |
| 4 | 2000 | 4 |

In `quest_instanced_battle_failed.pcap.xml`, chain 1 advances to 2 after 77 seconds. In `quest_instanced_battle_full8(blizziv).xml`, chain 1 starts over after 90 seconds. This is consistent with an 80-second window for 8000. In the latter file the first five awards with a 50% initial bonus show 50%, 70%, 75%, 80% and 90%. Verify the lower-level windows and higher chains before using one timer table for every territory.

### Field quest claims

Across 42 triggered monster spawns in the 3.3 captures, Create (0x0190) carries the quest event ID at 0x10, the triggering player's entity ID at 0x14 and the range or object layout ID at 0x18. All have a zero parent ID and active type 2. The initial target can differ from the owner. The 22 solo claims use type 1 at 0x7f and the player entity ID at 0x80. The other 20 use type 2 and a 64-bit party ID. No subsequent FirstAttack (0x01a2) was observed for those spawns.

For example, `full_cap_00001_20160703152231.xml` shows quest 67216 spawning layouts 5854715 and 5854716 from range 5854728. In `quest_battle.xml`, quest 67161 spawns layouts 5864455 and 5864456 from range 5858517 with a party claim. The personal quest owner stays the same when party membership or enmity changes.

All 42 field quest Creates set the display flags at offset 0x90 to 0x03. The 22 type 1 claims and 20 type 2 claims agree, including four spawns seen by a bystander. Run [auditCaptureGaps.py](../../tests/xiv_offline/auditCaptureGaps.py) on the XML exports and check the field quest Create totals. The offline server sets those bits for live quest enemies and preserves other flags. Quest ownership supplies the initial claim while the first hostile action still establishes combat ownership. A companion can hit first without taking the quest owner's claim.

The offline server also sends FirstAttack directly to each viewer immediately after Create and refreshes the claim on entry into combat. This is a compatibility measure for reports of unclaimed quest nameplates. The initial ownership broadcast can run before the enemy has viewers. Re-entering range should preserve the original player or current party claim.

Check the nameplate before attacking, after the first enemy swing and after returning to range. Try an object search (65633), the mead trade (65974) and a circle (67217). The owner's nameplate for the enemy should be red. A bystander should see the same owner without receiving credit. Repeat in a party and compare with an untouched ordinary enemy.

### Follow-up checks on 21 December

- **Transfers and directors.** A warp acknowledgement can finish only at its expected destination. Instance updates wait for director initialization. Stinging Back starts at sequence 1 with objective byte 0 set to 1, matching the first `0x226` after `0x321` in the guildhest roulette recording. Route steps cannot also set the sequence when a script owns the objective bytes.
- **Battle leves.** A late director reply now checks the original instance, player life, initialization deadline and remaining time before releasing staged actors. The 30-second initialization timeout is a local recovery rule.
- **EXP.** The ARR files `quest_instanced_battle_full.xml`, `full2` through `full6` and `quest_instanced_battle_failed.pcap.xml` yielded 40 source-linked awards. For each, match the fourth argument of self control 7 to the spawn in the same zone and check its layout against the quest timeline. [MonsterRewards.h](../../src/xiv_offline/MonsterRewards.h) uses the rounded median of amount times 100 divided by (100 + bonus percent) for 17 combinations of territory, base and name. These are estimates. The local rate and current player's bonuses still apply. The two Tactical Planning groups give 198 and 209 at +120%. The captured Duty Finder role indicators provide no evidence for a daily roulette payout.
- **Inventory.** Gil shops, buyback, company exchanges and dungeon loot check unique items across bags, worn equipment and the Armoury Chest. The offline gathering command uses the matching GatheringPoint count when it is unambiguous. It keeps four attempts for locations without a reliable match.
- **Retainers.** The standalone `0x106` request had eight zero bytes and the reply had 384 bytes with an occupied first entry and zero padding. Sapphire sends an empty roster for this lookup in offline mode. The empty case is inferred. The bell now opens event 0xB000A with scene 0 and flags 0x2000. It sends eight indexed 0x1AB slots followed by a 0x1AA summary in one context. Tests cover refresh, close and invalid selection. Hiring, stored inventory and gil transfers remain separate work.

No loading gate was added for `0x330`. The 3.3 client sent journal command `0x2BF` on closing the journal without a tracking change. The unidentified zone initialization controls still need controlled recordings.

## 1. Route event orders by handler and operation

[PacketCommandHandler.cpp](../../src/world/Network/Handlers/PacketCommandHandler.cpp) recognizes command `0x328`, but routing it straight to the current territory loses multiple exchanges. The 406 requests in the XML divide into four groups. Handler names follow [EventHandler.h](../../src/world/Event/EventHandler.h).

| Requests | Handler and operation | Recorded response or context |
| ---: | --- | --- |
| 7 | `0x00110001`, order `0x80000000` | All seven have a matching self control `0x6D` with words `(0x00110001, 0x80000000, 1, 0, 0, 0)`. Includes Copperbell, Sastasha, Tam-Tara and join in progress. |
| 11 | Instance `0x8003xxxx`, order `0x40000001` | Eight are immediately followed by client scene return `0x1D7`. The other three in Sohm Al precede command `0x134`. Preserve the third argument and trace it against the scene. |
| 387 | Gathering point `0x0003xxxx`, order zero | All 387 have a subsequent matching `0x6D` by handler ID, consuming one pending request per reply. The remaining five words were `(0,0,6,0,0)` 382 times and `(0,0,4,0,0)` five times. |
| 1 | Guild order officer `0x00180001`, order zero | `df_guildhest_roulette.pcap.xml` returns the handler ID followed by five zero words. |

[InstanceContent.cpp](../../src/world/Territory/InstanceContent.cpp) already constructs the seven-sample reply in `onDirectorSync`. That path is wired to command `0x327`, absent from these XML streams. The `0x328` handler requires the instance director ID, which excludes `0x00110001`. Its cutscene case checks `0x40000002`. [Territory.cpp](../../src/world/Territory/Territory.cpp) has an empty default handler.

**First test.** Replay `df_register_enter_copperbell` with director `0x80030003`. Answer the exact `0x00110001` request once. Keep the separate `0x321` initialization and `0x226` director variables for the active instance. Repeat for join in progress, scene skip, wipe and re-entry. Keep support for existing commands and validate active handlers. Do not treat all `0x328` requests as ready signals.

**Other systems.** Use `after_login_mining` to test a burst of five gathering requests. Verify the 4 and 6 against node data before assigning a meaning. The guildhest sample supports a menu regression test, with no evidence for additional encounters or rewards.

## 2. Separate server instance IDs from transfer data

The following are the first five words of self control `WarpStart` (`0xCF`). Entries count XML occurrences, which include overlapping clips.

| Scenario | Observations | Words |
| --- | ---: | --- |
| Duty or quest battle entry | 23 | `11, 1, 1, territory type, 1`. All 22 with a subsequent unambiguous InitZone matched its territory type. |
| Exit | 21 | `12, 1, 1, destination, 1`. Nine destinations were zero. Twelve were the next territory type with bit `0x8000` set. |
| Ordinary teleport | 13 | `4, 1, 0, territory type, 1` |
| Accepted party teleport | 1 | `4, 4, 0, 130, 1` in `party_and_friend` |
| Town transfer | 6 | `14, 4, 0, territory type, 1` |

### Quest-dependent zone layers

[InitZonePacket](../../src/world/Network/PacketWrappers/InitZonePacket.h) resolves LayerSetId at offset 0x08 on login and zone entry. [QuestRequirements](../../src/world/Quest/QuestRequirements.cpp) indexes both territory columns of the 3.3 Story sheet. The sheet supplies 61 nonzero changes across territories 212, 351, 395, 427 and 433. Each ID appears in the destination's LVB layer-set table. Only the sheet data is cached. Characters sharing a territory can be at different milestones.

The resolver checks later Story rows first, then descending sequence within each row. It preserves the previous layer across zero entries and treats a completed quest as having passed its acceptance thresholds. Unmatched destinations retain zero. The supplied captures contain no Waking Sands entry, so the ordering and persistence rules are inferred from the client data.

The Solar is part of territory 212. After turning in The Scions of the Seventh Dawn, ManFst206 moves the player to pop range 4148347 with a local Warp. No InitZone follows that move. [WarpTask](../../src/world/Task/WarpTask.cpp) resolves the moving player's layer at execution time and sends it at Warp offset 0x04. Observer and companion packets keep zero. The captures do not include a local warp in a story-layer territory.

For a client check, turn in The Scions of the Seventh Dawn and check the Solar for duplicate Scions. Both InitZone and the subsequent Warp should log layer 90338. Leave and re-enter the Solar after accepting A Wild Rose by Any Other Name (90339). Check that the previous NPC group disappears. Reconnect inside and compare the room and NPCs with a fresh entry.

### Transfer follow-up

| Self transfer | 3.3 XML evidence | Server behavior |
|---|---|---|
| Same territory | All 11 complete sequences have one Warp (0x194), WARP_REPLY (0xCE), then FINISH_LOADING. One more reply appears in a partial clip. | Send a single typed Warp. Refresh the landing cell on acknowledgement, with a fallback on FINISH_LOADING. |
| Content entry or exit | 22 of 23 type 11 starts reached InitZone before the recording ended. All 21 type 12 starts reached InitZone. None of those 43 sequences had an intervening self Warp or MoveTerritory. | Send WarpStart and enter the new zone directly. Keep the instance GUID internal. |
| Other zone changes | All 15 MoveTerritory (0x06A) samples followed types 1, 4 or 14 and preceded InitZone. | Send MoveTerritory with the client territory type. |

[WarpMgr](../../src/world/Manager/WarpMgr.cpp) checks the requesting session, original zone and queued task before moving the character. A replacement request or logout invalidates delayed work. FINISH_LOADING releases BetweenAreas. Command 0x330 was absent before Appear on 23 recorded InitZone transitions. The 3.3 Sastasha, Tam-Tara and guildhest recordings set both conditions 26 and 48 inside a duty and clear both on return. The client needs 48 for the Duty Menu. The single accepted party teleport follows a 0xCC invitation and an all-zero 0xCB answer with a mode 4 transfer to territory 130. Offline companions do not issue invitations. Unsolicited answers are logged and ignored. The supplied captures contain no rejection. [Replaying the invitation locally](../capture-audit.md#22-december-live-client-checks) showed that No sends 0xCB with first argument 1. The client remained in Limsa.

Personal teleports invalidate the previous quote on replacement, cancellation, interruption or a superseding transfer. The server validates the destination before charging and consumes the quote once. Regression tests cover invalid replacement, missing tickets, reduced funds and a duplicate attempt.

The three MVPRequest (0x26E) bodies contain a director, a zero word and a 64-bit character content ID. The two full dungeon votes select IDs present in the preceding MIPMemberList (0x306). The partial guildhest clip contains the selected ID in the following party list (0x199). Treat these as commendations. Exit and loading completion proceed independently.

**Loading conditions.** All 12 `0xCE` replies have zero arguments and follow a local self Warp in the transfer sequence. All 73 `0x330` commands also have zero arguments. The previous outbound message was FINISH_LOADING 49 times, scene return 23 times and command `0x133` once. Keep FINISH_LOADING independent of `0x330`. In 284 event pops with a condition update within the next nine packets, 12 had BetweenAreas set. All 12 had transfer or director teardown traffic within 24 packets either side. Test vendor close and normal quest turn-in separately from scripted travel. These observations cannot establish the cause of an earlier lockup.

## 3. Match journal and event updates

**Quest EXP.** In `emote_quest.xml`, the player gains 110 EXP six packets before the completion flag for For Friendship (65576). Its minimum class level is 1 and its quest level offset is 1. [QuestMgr](../../src/world/Manager/QuestMgr.cpp) reads `ParamGrow` at their sum, giving `50 × 55 × 4 / 100 = 110` instead of 50. All 23 other turn-ins with a nearby EXP award had zero offset and matched their original amounts. [QuestTests](../../tests/xiv_offline/QuestTests.cpp) checks the credit for For Friendship and five Limsa quests after the configured quest multiplier.

**Emote events.** In `emote_quest.xml`, the last four request bytes of `StartEmoteEvent` are `05 3B 86 FA`, `12 3B 86 FA` and `0B 3B 86 FA`. The server echoes only the first byte as the argument in both `PushEventState` and `PopEventState`. Reading the first two bytes gave the scene script the right dance ID after truncation but sent 0x3B0B back to the client. The First Contact regression uses these padding bytes with Komuxio's actor and checks the event argument, the post-dance trade and a canceled reward.

**Quest objective notices.** Across 215 XML captures, 36 files contain 65 notices with quest handlers. In 63 cases the next packet updates the matching quest slot (`0x1E1`). In `quest_battle12`, `0x259` intervenes. One notice in `full_cap_00001_20160703152231` goes straight to event finish. Of the 62 `Notice2` packets (`0x1E9`, 16-byte body), 54 declare zero arguments, one declares one, and seven declare two. Three `Notice4` packets (`0x1EA`, 24-byte body) carry a count, total and icon. Ignore unused bytes when comparing captures.

`emote_quest` shows handler 65576 checking off rows 0 through 4 in slot 10. The last update advances to sequence 255. `quest_cure` shows handler 65628 checking off rows 3 and 4. In `quest_battle3` and `quest_battle4`, handler 67162 checks off row 2 before row 1 in the same sequence. [QuestUpdatePacket.h](../../src/world/Network/PacketWrappers/QuestUpdatePacket.h) uses the previous sequence's QuestTodo entries for missing notices and preserves explicit script progress. [QuestTests.cpp](../../tests/xiv_offline/QuestTests.cpp) checks packet order, IDs, counts, and suppression of repeated notices. Verify the blue objective overlay in the 3.3 client.

**Kill progress.** The three `disappearing_npc` clips show `Notice4` arguments (1, 3, 22627), (2, 3, 22627) and (3, 3, 22627) on handler 67156, row 0. These are item interactions. Applying this same format to counted monster drops is an inference. The 3.3 sheet for Questions and Lancers maps balloon kills to row 7, with six fingers and icon 25911. Test a partial stack after login, the sixth kill and the subsequent campfire trade. Plain hunts use `Notice2` with the current and required counts. Explicit script notices take precedence over inferred counter changes.

- **Completion order.** All 30 recorded turn-ins have a single mode `0x1B` map batch immediately before the journal sequence. The server sends `BeginMapUpdate`, the markers and `FinishMapUpdate`, then clears the slot (`0x1E1`), sets the completion flag (`0x1E3`) and updates tracking (`0x1EE`). [PlayerQuest.cpp](../../src/world/Actor/PlayerQuest.cpp) removes the tracked slot and applies completion and reward flags in memory before [MapMgr](../../src/world/Manager/MapMgr.cpp) builds the batch. The slot notification skips its usual quest-only refresh on completion. Abandon and journal changes keep mode `0x01`. [ShopTests.cpp](../../tests/xiv_offline/ShopTests.cpp) checks that turning in Jumping at Shadows unlocks The Valued Vilekin on the same North Shroud NPC (layout 1146890) without zoning. Check the normal map in the client after the turn-in.
- **Full tracker.** In `emote_quest`, accepting quest 40 in slot 10 shows slots `0,6,8,9,10`. After turn-in the list is `2,0,6,8,9`. Sapphire clears the tracked slot and only inserts into an empty position. Test five occupied positions, a sixth quest, manual tracking, turn-in and relog. The sample shows a refill, but cannot establish a universal eviction rule.
- **Journal settings.** The two `0x2BF` requests carry `(1,194,0,0)` and `(1,1619,0,0)`. Both IDs occur in quest updates in their respective clips. There is no immediate Tracking reply. The last observed sequences were 255 and 1 respectively. The next server packets were 0x192 and 0x142. The handler logs the mode, quest and current tracking state without changing saved tracking. The [22 December check](../capture-audit.md#22-december-live-client-checks) reproduced (1,194,0,0) on a plain journal close. Mode 1 alone cannot identify a tracking change. The [background retest](../capture-audit.md#22-december-route-and-service-retest) did not change the tracking icon. Compare this baseline with explicit changes from normal to prioritized to hidden and back before changing persistence.
- **Packet sizes.** All 20 two-argument notices use `Notice2` (16-byte body). Three three-argument notices use `Notice4` (24 bytes). The two-argument resume in `df_guildhest_roulette_hoth_exit` uses `ResumeEventScene2`. [EventMgr.cpp](../../src/world/Manager/EventMgr.cpp) now uses inclusive checks in `sendNotice` and `resumeScene`. The [4.x Clearing Steer run](clearing-steer.md) adds evidence for a four-argument start notice and a one-argument result. The opening payload still needs verification in 3.3.

### Camera scenes, 22 December

The 3.3 captures contain 106 distinct event and scene pairs with flags 0x2000 and 86 with 0x2001. None of those pairs use a camera in the [generated list](../../src/world/Event/CameraScenes.inc). A scene can suppress the default camera without setting up a shot. The recordings also show three transitions that retain 0xF8402EFB across a fade or skip. Those exceptions are keyed by both IDs in [SceneFlags.h](../../src/world/Event/SceneFlags.h).

[EventMgr](../../src/world/Manager/EventMgr.cpp) applies the presentation flags before selecting the EventPlay packet and updating the player's cutscene state. A directed scene fades out, disables the default camera, hides the interface and hides other players and companions. Existing flags for audio, props and skipping stay in effect. City openings, transport movies and dedicated director movie scenes have separate rules. Generic duty setup can run without a movie and keeps its existing flags.

The 3.3 PC client supplies 2,138 quest scenes, 246 quest battle scenes and 47 custom talk scenes with camera calls. These counts include client handlers that Sapphire has yet to implement. The generator reads function definitions, nested callbacks and named helpers without executing Lua. It maps battle scripts through QuestBattle and its subnumber. To verify the table from the Sapphire root, run `python tests/xiv_offline/generateCameraScenes.py <game/sqpack> --check`. Omit `--check` to regenerate it.

For a visual check, follow You Can't Take It with You (66408) from trade scene 4 through camera scene 5. Confirm that the UI and bystanders return after playback and after skipping. The automated test checks the flags and event state, including a stale return. Rendering still needs a client check.

### Normal map and Examine checks, 22 December

**Shared quest destinations.** With a Little Elbow Grease (66407, turn-in) and You Can't Take It with You (66408, sequence 2) point to the same Eastern Thanalan NPC at layout 4248257. The supplied map batches show offer and locked icons. They do not establish how the original server handled this overlap. [MapMgr](../../src/world/Manager/MapMgr.cpp) now sends an explicit marker for a tracked step with one unconditional NPC destination in the current territory. The quest test checks both handlers on the shared layout, a zone change, the move to layout 4100772 and removal. Check the normal map in the 3.3 client for overlapping labels or duplicate icons. Branching and area objectives still rely on the client.

**Examine.** The 3.3 Inspect body is 984 bytes. Fourteen 40-byte equipment records start at offset 64. The server now resolves spawned visitors and companions for the requesting player and reads their equipped items. The visitor test compares every slot and rejects a different observer and a departed visitor. Nameplate tags alone do not establish Free Company membership. Profile requests return an empty profile without a company record. Check the equipment pane and company line in the client.

## 4. Measure two separate combat intervals

[The CSV](npc-timing.csv) contains 298 rows for 213 action IDs. Each interval has its own sample count. Use the rows as test references. Low counts, movement, interrupts and overlapping targets make individual medians unsuitable as exact constants.

| Advertised NPC cast | Pairs | Median from RequestCast to ActionResult |
| ---: | ---: | ---: |
| 700 ms | 490 | 999 ms |
| 1,700 ms | 286 | 1,988 ms |
| 2,200 ms | 594 | 2,499 ms |
| 2,700 ms | 177 | 2,998 ms |

Across **1,679** matched casts, the result followed the advertised end by a median **298 ms** (10th–90th percentile 233–350 ms). Denn's action 556 advertised 3,200 ms and produced results at 3,503 and 3,510 ms. [Action.cpp](../../src/world/Action/Action.cpp) subtracts 300 ms only for territory 164 and Sastasha action 556 and uses the shortened time for execution. [ActorCastPacket.h](../../src/world/Network/PacketWrappers/ActorCastPacket.h) advertises that same time. Separate the displayed cast length from the scheduled result. Verify existing script overrides before generalizing.

The second interval, **ActionResult to first ActionIntegrity**, has 5,257 pairs and a median of **647 ms** (480–1,112 ms). Action 870 measured 590 ms across 1,454 pairs, 967 measured 839 ms across 133 and 120 measured 1,068 ms across 186. [ActionResultBuilder.cpp](../../src/world/Action/ActionResultBuilder.cpp) queues both result types with 300 ms. [ActionIntegrityTask.cpp](../../src/world/Task/ActionIntegrityTask.cpp) also executes effects, so changing that delay alters gameplay. Test hit resolution, death, healing, interrupted casts and wipe cancellation with a simulated clock. Packet timestamps alone cannot locate the instant the server chose targets or applied damage.

## 5. Party positions and enmity display

- **Party map updates.** `PartyPos` (`0x14C`) occurs 847 times across 59 XML streams. The median spacing across 783 distinct same-zone raw packet pairs is 5,007 ms (5,000–5,072 ms). All 235 in territory 164 of the full Tam-Tara XML have valid flags in the first four positions. [ServerZoneDef.h](../../src/common/Network/PacketDef/Zone/ServerZoneDef.h) defines eight slots. No world sender was found. Implement a five-second update in party order, zero unused slots and verify coordinates on the map across an elevator ride, wipe and reserve swap. Actor creation, visibility and pathfinding still need independent tests.
- **Zero enmity.** Of 5,967 nonempty target rankings (`0x19B`), 290 included a zero value. In 205 of those the zero belonged to a previously created player. All rankings were descending or tied. [HateListPacket.h](../../src/world/Network/PacketWrappers/HateListPacket.h) filters out zeros. Test a party member who has yet to hit an add and verify the UI without granting artificial threat.
- **Independent updates.** There were 6,054 rankings and 3,463 attacker lists (`0x19C`). Only 2,119 attacker lists immediately followed a ranking in server traffic. [PacketUtil.cpp](../../src/world/Network/Util/PacketUtil.cpp) queues both together. Compare separate updates on target changes, heals, Provoke, enemy death and combat end. Keep explicit empty lists to clear stale UI.

### Companion teleport effects

The 3.3 observer stream in `full_cap_00001_20160703152231` uses Order (`0x142`) for other players. Teleport departures use category `0xD4` with words `4, territory, 0, 0, 1`. The last word occupies offset 20 in the 24-byte body. Teleport arrivals use category `0xC8` with animation 3. Fresh arrivals carry flag `0x20` in Create until Appear. A local teleport can reuse an existing actor with Warp.

[CompanionWarp.h](../../src/xiv_offline/CompanionWarp.h) applies these observer effects to virtual companions. A call queues Create and Appear in order. Catch-up queues Warp and Appear with the same actor ID. Dismissal frees the client slot about a second after the effect starts, or sooner on recall or zoning. This interval follows Sapphire's local warp delay. The recordings contain a range of deletion times. Check the duration and animation visually in the client.

## 6. Shops and zone initialization

**Buyback metadata.** In `shop_menu_sell_batfang_99`, the sale request names container 1 and slot 14. The 179-word reply has value 2 at zero-based word 38. After selling distilled water from container 0, the bat fang moves to the second record and the 2 moves to word 39. In both reopened shop lists the bat fang is first, followed by water. [ShopMgr.cpp](../../src/world/Manager/ShopMgr.cpp) leaves the word-38 group zero and iterates the same newest-first deque for both forms. Add a two-merchant test for reopening and buying back either item by index. The extra field may describe the item or its source. Vary one item across bags before naming it. The recordings show list presentation, with no confirmation of a completed repurchase in those two clips.

**Unknown controls.** All 68 sets in 40 XML streams have the same ordering around inventory initialization. Self controls `0x169, 0x54, 0x23D` precede eight `0x16F` controls indexed 0 through 7 with the other words zero, then `0x1B2, 0x1B2, 0x1B1`. The first arguments of the first three controls were (0,0,13) in 64 cases, (30,0,13) twice in Hands of Healing and (0,0,0) twice on new Gridania characters. The server omits these controls until their meaning is established.

**Inventory initialization.** All 68 sequences match the 0x1B5 item message (0xFFFFFFFF, 3, 1000, 0) and the operation fields. The server creates temporary HandIn storage (2005) with operation 1, uses GearSet0 (1000) as both endpoints for operation 19 and finishes the shared context with type 5 and packet count 3. HandIn is excluded from saved bags.

## Coverage and reproducibility

- The XML baseline covers 215 exports in `3.3_3.35(2)(1)`, 202 distinct ordered IPC streams and 411,167 IPC messages. Counts deduplicate identical whole streams. Partial overlaps such as entry and full-run clips remain. Counts describe packet observations, not independent playthroughs.
- Reassembled 221 files from `3.3_3.35`. Six yielded no usable game IPC. There were 203 distinct nonempty streams with 412,486 decoded IPC messages, including 687 in `stu_login`. Two incomplete bundle tails were skipped. These totals overlap the XML and must not be added. All IPC segments in 12 loose PCAPs also occurred in the main raw folder. Of 17 loose XML captures checked separately, the 2016 `test.xml` adds 14 low-opcode messages over Central Shroud. Other years and unverified formats are excluded from 3.3 counts.
- Timing uses server bundle milliseconds from the raw captures. Reassemble IPv4 TCP by flow and sequence number, inflate compressed game bundles, then read IPC bodies after the 32-byte segment headers. Reset matches at InitZone. Identify battle NPCs from Create (`0x190`, kind 2, nonzero name ID). Match the latest `0x196` per actor to `0x146/147` for the same actor and action within 20 seconds. Match results independently to the first `0x141` with the same nonzero result ID within 10 seconds. Deduplicate identical ordered segment pairs across clips. Group by action and rounded advertised milliseconds for casts, and by action for integrity. Percentiles use sorted zero-based index floor of N times the percentile. No player names, account IDs or raw payloads are exported.
- Existing offline checks passed for 112 captured layouts across five duties and 22 encounter coffers. These checks cover configured identities, HP, observed actions and item references. They do not verify runtime timing, loot probabilities, live UI behavior or Copperbell boss mechanics. The Copperbell clip covers entry only.
