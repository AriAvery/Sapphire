# Sapphire audit of the supplied 3.3-era captures

**18 December 2026 · Static comparison with the local XIV Offline checkout**

The numbered findings and CSV exports describe the checkout before the fixes below.

The [22 December capture comparison](capture-audit/remaining-gaps.md) covers the Sohm Al boss models and wings, party Limit Break, duty timers, quest script coverage, inventory and client commands.

The [19 December project-wide follow-up](capture-audit/project-followup.md) records the findings, changes and remaining client checks for transfer and event routing, journal updates, [NPC timing](capture-audit/npc-timing.csv), party positions, enmity and shops.

[Capture inventory](capture-audit/files.csv) · [Packet and command coverage](capture-audit/packets.csv) · [NPC layouts, actions and EXP](capture-audit/actors.csv)

## Remaining ARR priorities

1. **Repeat Flicking Sticks without staging the opening.** Reproduce the lookout reset and the stall on the upper stairs. Compare wave timing and [payouts](duties.md#guildhest-completion-rewards) with a reference clear when available.
2. **Record an explicit journal tracking change.** Compare normal, prioritized and hidden states for a single active quest. The [unidentified zone controls](capture-audit/project-followup.md#6-shops-and-zone-initialization) also need controlled reference captures.
3. **Check a fresh Wish List addition from search.** The offline market catalog is empty. Retainer storage and delivery transactions still need separate implementation.

### 22 December route and service retest

**Flicking Sticks and Taking Names.** A guard behind the middle gate kept the guard post active, and five outlaws on the upper deck could block the approach to their own gate. The revised sequence starts Slithertwine 3649667 after the middle crate falls and outlaws 3649668 through 3649672 after the upper crate falls. The last two outlaws follow separately. The same 29 combatants keep their positions and stats. Removing 64 unused objects with base ID 2000989 freed client object slots. The retest logged no slot exhaustion.

The test server cleared the two opening groups while the player stood at the entrance. From there the player walked and jumped through all three barricades with three guests, without repositioning, scripted kills or HP changes. The crates fell at 10:11:32, 10:14:17 and 10:14:54. All three gates stayed hidden and passable. The largest step in the position log was 2.97 units. All three guests passed within 1.6 units of (-183, 50, -128) and 2.1 units of (-200, 56, -121). Outlaw 3649669 stalled at 520 HP on the stairs until the player moved farther up. The encounter continued without resetting.

Stikflix started at 8,100 HP. The run showed groups of 3, 9 and 12 small bombs and a large bomb. The party defeated Stikflix at 10:21:37 and earned 10,710 EXP and 2,920 gil. Command 0x328 for director 0x80032718 arrived with order zero 6.34 seconds later. Manual Leave sent order 0x80000001 and returned the player to territory 129.

On an earlier attempt, lookout 3649534 stalled and the replacement group could not be targeted after a reset. One reentry crashed the instrumented server. Three subsequent entries after rebuilding the server and scripts together succeeded. The cause remains unknown.

**Journal.** With Unicorn Power (194) selected, the background controls could open the map and close the journal but could not change the tracking icon. Closing sent 0x2BF with (1, 194, 0, 0) and the objective stayed visible. The [3.3 patch notes](https://na.finalfantasyxiv.com/lodestone/topics/detail/197e9c8b2f04efdecffe26bebe43b40551d1e3e8) distinguish normal, prioritized and hidden quests. An empty marker alone does not establish that a quest is hidden. Tracking persistence is unchanged.

**Services.** The test server positioned the player near each service in Limsa. The client targeted the actual actors and opened their windows.

| Service | Live observation |
| --- | --- |
| Summoning Bell | Event 0xB000A, scene 0, yielded request 13 with no arguments. The client reported no hired retainers and returned SUCCESS with one word, 0xFFFFFFFF. |
| Market Board | Event 0xB0027 opened the empty Wish List. With item 13316 seeded in the test character's file, Remove cleared the star and the file. Add restored both. A second removal and refresh showed an empty list. The client advertises ten items. Normal search returned no rows with the catalog loader disabled in [MarketMgr.cpp](../src/world/Manager/MarketMgr.cpp). |
| Delivery Moogle | On the Upper Decks, NPC 1003567 opened the empty Unopened tab twice. Both closes returned SUCCESS with zero arguments for event 0xB0002, scene 1. |

### 22 December live client checks

A disposable level 30 Marauder used a separate local server and database. The test server staged the queues and replayed the recorded party teleport invitation. The client selected Withdraw, Commence, Leave and No. These checks cover guest matching with `!vparty match`. The client did not register through the normal duty list.

| Check | Live observation |
| --- | --- |
| Withdraw before entry | Confirming Withdraw in Sastasha's Duty Ready window sent 0x1FB with byte 1. Registration cleared before timeout. The character stayed in Limsa without a party and immediately requeued. |
| Companion entry | Commence sent 0x1FB with byte 0. Three guests joined, the client showed Light Party, and all four members synced to 18 in Sastasha. |
| Leave during a duty | With condition 26 alone, U opened the registration list. Adding condition 48 restored the Duty Menu. Leave and confirmation sent command 0x328 with director 0x80030004, order 0x80000001 and force flag 0. The return restored level 30, dismissed all guests and loaded territory 129 at X 9.8, Y 11.3. |
| Decline a party teleport | Replaying self control 0xCC with words (0, 9, 1, 0, 0, 0) prompted for Ul'dah. No sent 0xCB with first argument 1 and remaining arguments zero on two runs. Territory 129 and the 5,000 gil balance stayed unchanged. Offline guests do not initiate offers. |
| All's Well | All three guests synced to 26, followed the player and fought the opening group. The client displayed EXP for three defeats. Scripted completion paid the repeat reward. Leave sent the same manual exit order with director 0x80032717, released the guests and restored level 30. |
| Stinging Back | The test server placed the player by Chanter 3804030 and reduced its ally to 120 HP. The client showed Cure casting. A late Brutal Swing stunned the caster after the ally gained 37 HP. On retry, Brutal Swing during the visible cast removed the bar and showed Stun. The ally remained at 120 HP through the expected completion and gained HP on later casts. |
| Pulling Poison Posies | After the server positioned the party leader near the Toxic Battrap, the player used Heavy Swing. The purple pool and a red status icon appeared. The icon was present with poison (18) and absent when the status cleared. The guests finished the fight. The Battle tab showed Arlette Hill using Bloodletter and the Battrap taking 38 damage. The visible lines did not name a killer. |
| Journal | With only Unicorn Power (194) in the journal, opening the journal and closing it without editing tracking sent 0x2BF with (1, 194, 0, 0). The objective stayed visible. The same words appeared on three closes. The background controls did not produce an explicit tracking toggle. |
| Service scenes | Starting the delivery, bell and market scenes directly in Limsa did not open their windows. The mail scene (0xB0002, scene 1) returned an unknown result. The bell (0xB000A) and market (0xB0027) returned BEFORE_PLAY on scene 0. No events remained active. These attempts used substitute actors. The [retest](#22-december-route-and-service-retest) used the actual services. |
| Battle log | The test server reduced individual Chanter targets to 1 HP for a direct hit and a Fracture tick. The Battle tab showed "You defeat the Redbelly chanter." for direct damage and "The Redbelly chanter is defeated." for periodic damage after clearing the target. During a separate party fight the log showed "Arlette Hill defeats the Redbelly chanter." The client displayed EXP in each case. |
| Flicking Sticks | The party defeated the eight enemies before the first barricade. The client showed Bomb Toss warnings and damage. Tab selected the barricade from the stairs, but the closed gate blocked Heavy Swing against its own attackable actor. After the fix, Heavy Swing hit, the party reduced the crate from 1,050 HP to zero, the gate disappeared and the guards attacked. |

The barricade retest used a scripted skip past the two opening groups and placed the party leader at the original stair position. The live server reported clear sight to the crate alone until it fell. The route test checks that distinction at the same position and checks that all three gates open when their crates fall.

The client also selected the middle and upper barricades with Tab. Heavy Swing landed on both, the guests attacked and both crates reached zero HP. The middle encounter reset once while the player waited. On the next attempt the server cleared the guards and moved the player between checkpoints. Both upper crates were still visible in the last frames before the moves. This run does not establish that the party can walk the entire path.

During the Stikflix fight the test server adjusted boss HP. It logged 3, 6, 9 and 12 simultaneous casts of action 405, then one 1921 at low HP. The client showed overlapping orange circles and a larger warning. The party defeated Stikflix and earned 10,710 EXP and 2,920 gil. The client sent order zero six seconds after the kill. Manual Leave returned the player to Limsa at level 30 with 7,920 gil and no guests.

Six seconds after completion, All's Well sent 0x328 with director 0x80032717 and all other words zero. A test-only zero reply had no visible effect. The same notification followed the combat clear of Pulling Poison Posies (director 0x80032715) by six seconds. The server recognizes this notification for those three guildhests only after completion, without repeating payment or initiating an exit. A reference clear is still needed to determine whether the original server replies. The [transfer comparison](capture-audit/project-followup.md#transfer-follow-up) covers the distinct exit encodings.

### 21 December live client checks

The 3.3 client logged into a separate local server as a disposable level 30 Marauder. Teleports used the game menu. A temporary test server queued and accepted solo duties, triggered exits and set battle outcomes. The client played the scenes and sent the loading replies. This run does not cover normal matchmaking, quest credit or a manual Leave button.

| Check | Live observation |
| --- | --- |
| Local teleport | Limsa Lominsa Lower Decks charged the displayed 100 gil once. Warp acknowledgement preceded finish loading in territory 129. |
| Cross-zone teleport | New Gridania loaded at the aetheryte and charged 618 gil. Both teleports together reduced the balance from 5,000 to 4,282 gil. |
| Sastasha | Duty Ready, opening scene, level sync, timer and first objective appeared. An early exit returned the character to New Gridania at X 12.0, Y 11.9 and restored level 30. |
| South Shroud quest battles | Battle 56 returned with zero on failure and success. Battle 17 returned with zero on failure and 0x8099 on success. The client reported success for scene 60001 on both clears. All four exits loaded territory 153 at X 25.1, Y 19.9. |
| Enemy Strongholds | The original spawn was 346 units from the nearest enemy. The corrected spawn faces the hatchlings. With enemies cleared and the character positioned by the test server, both levers accepted client input. The first gate changed state and the final passage visibly opened. |
| Stinging Back | The new entrance loaded on the approach to the Redbellies. The client showed the two Chanters in combat. The server logged an interruption of action 1009 on layout 3804030. |
| Pulling Poison Posies | The purple pool appeared. After a wipe the character initially regained full HP but stayed face down while moving. Keeping the dead state until the client finished loading restored the standing pose on retry. |
| The Bowl of Embers | The test server triggered the inner and outer patterns in turn. Multiple warnings appeared together in each pattern. A wipe during the outer cast cleared the warnings and returned the character standing. The outer warnings appeared again on retry. |
| All's Well that Ends in the Well | The corrected entrance loaded and the client showed paralysis and pacification. A scripted kill paid 10,280 EXP and 2,800 gil. A second run with scripted completion paid 2,060 EXP and 140 gil. |
| Flicking Sticks and Taking Names | The corrected entrance loaded at X 20.5, Y 20.1. Scripted kills advanced the route through Stikflix and paid 10,710 EXP and 2,920 gil. Scripted completion on repeat paid 2,140 EXP and 140 gil. |

A scripted hit put the lower barricade on the enemy list. Orange bomb warnings appeared on the stairs. The client rejected `/target Barricade` from below the stairs. The test warps placed the player off the walkway, so this run could not confirm normal targeting or the boss's bomb pattern.

On both runs of each level 25 guildhest, the instance director received order zero about six seconds after completion. The server logged `Unknown order 0` after paying the reward. All four scripted exits still loaded Limsa Lominsa Lower Decks. The [recorded order zero](capture-audit/project-followup.md#1-route-event-orders-by-handler-and-operation) concerns the guild order officer (0x00180001), a different handler. Check the director reply and manual exit in a reference clear before assigning a response.

### 21 December follow-up

- **Transfers.** The server tests now exercise completion and duplicate acknowledgements on solo and party duty entry and exit. Quest battles 56 and 17 both end at director sequence 0xFE and return to territory 153. The former sends zero and the latter sends 0x8099. Only that specific battle 56 return overrides the normal completed quest rule. A personal teleport consumes its quote once. Replacement, cancellation and interruption clear stale quotes. Tests check missing tickets, a changed balance and a single payment for a same-zone teleport.
- **Combat.** An interrupted action cannot execute later. The encounter tests interrupt a Chanter heal, attempt a late completion and let the next cast heal. They check the warning times, encoded positions and interruption of all four inner and eight outer Ifrit plumes. Packet tests check the victim and both killer fields for player and companion IDs. These checks do not establish which lines appear in chat.
- **Character progress.** The database test reloads Lancer points as Dragoon and checks that Archer has a separate budget. Quest 67192 has sequence 2 event type 23 listeners for NPCs 1012413 and 1014413 in the installed Quest sheet. The recording only shows layout 5863980 with phrase 0. The installed HeaVna607 script and level data confirm layout 5917327 with say ID 1. Both NPCs expect the same spoken text. Tests run from the offer through the reward scene in both orders and reject premature, mismatched and repeated speech.
- **Offline services.** The wishlist persists in a per-character file under local. The server accepts up to ten items. Older lists of up to 20 items remain readable and allow removal. It reports zero market stock and one local request per entry. A failed edit returns result 1, an inferred value. The delivery moogle receives an empty five-slot page with the request key. The live client displayed an empty mailbox and an empty bell roster. Automated tests cover bell refresh and close. No mail attachments or retainer transactions are created.

Run `python tests/xiv_offline/auditArrCaptures.py <xml-folder>` from Sapphire to compare new 3.3 exports. The baseline has 202 distinct streams, 12 tagged and nine zero exits, 68 ordered inventory sequences, two journal configuration requests and one party teleport answer. Neither level 25 guildhest appears. The two journal commands and the accepted invitation alone cannot establish the toggle or rejection behavior.

## Armoury and rested EXP

The [3.0 patch notes](https://na.finalfantasyxiv.com/lodestone/topics/detail/8fe819184fa9f441fe018c134584e3bd75a7a4d1) set the Armoury bonus to 100% below level 50 and 50% from level 50. Compare the active combat class's actual level with the highest combat level. A tie gives no bonus. Kills and FATE completion qualify. [Players testing FATEs in 2015](https://forum.square-enix.com/ffxiv/threads/239991-FATE-s-giving-less-exp-or-not-updated-completely-yet/page3) observed rested EXP on kills and only Armoury on completion. [Contemporary reports](https://forum.square-enix.com/ffxiv/threads/284815) also identify synthesis and gathering as rested sources. Quest, exploration, leve completion, log and first-clear rewards stay separate.

The 215 supplied 3.3-era XML files contain the following fields. Offsets are relative to the IPC payload. All RestPoint values use seconds and are shared across class changes.

| Packet | Field | Observations |
| --- | --- | --- |
| PlayerStatus 0x01A0 | RestPoint at +0x14 | New characters start at zero. Returning characters show up to 604800. |
| PlayerStatusUpdate 0x019F | RestPoint at +0x0C | Repeats the balance after class changes, sync and EXP changes. ClassJob remains the active job. |
| OrderMySelf 0x0143, control 0x18 | Param1 | 1554 updates. In action_sprint.xml the values progress from 61783 to 61793 to 61803 at ten-second intervals. Updates continue at the cap. |
| OrderMySelf 0x0143, control 0x07 | Params 1 through 4 | Base class, total earned EXP, combined bonus percent and source actor. |
| OrderMySelf 0x0143, control 0x2B | Params 1 through 3 | Base class, current EXP and remaining RestPoint. White Mage uses 6, Black Mage uses 7. |

In `df_sastasha_ttd_register_ttd_full_cap.xml`, a level 26 Conjurer synced to 19 earns 1041 at +170%. The first kill moves EXP from 53839 to 54880 and rested time from 63123 to 62060. Fifty awards in that capture spend 1063 seconds each. In `full_cap_00001_20160703152231.xml`, a level 53 Black Mage earns 540, 612 and 630 at different bonuses. Each spends 70 seconds.

The inferred full cost in seconds is the base award times 302400 divided by the unsynced level's NextExp, truncated to whole seconds and charged at least one second. A week's rest covers one level of bonus EXP at +50%. Other bonuses add to the percentage without increasing the cost. In `quest_instanced_battle_full6.xml`, the level 33 character has 180 seconds, spends 133 and then the remaining 47. The combined bonus falls from +170% to +129% to +120%. Fractional base rewards and rounding for very small awards remain estimates.

Sanctuaries come from the installed MapRange volumes. RestBonusEnabled selects the ranges that override rest and RestBonusEffective gives the value. Overlaps use the highest priority, including exclusions. Duty territories can share the same layout as fields and are excluded. The initial offline interval uses the character's last save timestamp and saved position.

For a client check, idle near a field aetheryte, leave the sanctuary, then change classes and defeat an enemy. Compare the shaded bar before and after each step and after logging back in. Check that quest rewards leave the balance alone.

## Map discovery

The July 3 capture `full_cap_00001_20160703152231.xml` contains 21 discovery replies (0x028C). Each of the eight field replies on maps 212 and 214 is immediately followed by GainExpMsg for 2,810 EXP and UpdateUiExp. The player crossed the 1,555,200 EXP threshold from level 53 to 54 between the two sets. The 13 dungeon replies on maps 227, 228 and 229 have no corresponding EXP award, including the final section. The server applies this behavior to other duties, including Copperbell.

The field model uses 0.5% of the current level requirement per section and another 5% for completion, before the launcher's exploration multiplier. An [ARR player report at level 43](https://jp.finalfantasyxiv.com/lodestone/character/4853167/blog/600110) gives approximate amounts consistent with [these percentages](https://www.reddit.com/r/ffxiv/comments/d9rivy). The 2,810 and 28,100 ceilings are estimates based on the observed field rewards. The capture has no field completion or level 50–52 sample.

Copperbell maps 34, 40 and 41 share discovery slot 13. Use the range's floor for the reply and mask, falling back to the territory map for ranges without a map override. Replaying a known section acknowledges it without awarding EXP. Existing character EXP and discovery bits are preserved.

## Implementation and verification

The offline smoke suite passed with the following changes on 18 December 2026.

- **Defeat messages.** Death now queues defeat before reward callbacks. A test server traced one defeat, one source-linked EXP award and one total update in that order for both a direct kill and a periodic kill. A stay-alive hit gave no reward.
- **Movement.** Both the 24-byte field and 40-byte instance formats update the current position. Tests distinguish current from predicted coordinates and reject truncated packets and non-finite positions. Zone initialization flags remain unchanged.
- **Balance.** The three Copperbell gatekeepers now have 1,239 HP each and Madison's two first-encounter guards have 1,068 each. Denn awards an estimated 3,333 base EXP before local rates. The separate first-clear award and unidentified Sastasha kills remain unchanged.
- **Sastasha.** The two Rambade recordings identify the parrot as BNpcName 108 in the third 32-bit field of NpcYell. The first fight uses escape line 922 and the second uses 923. The schedules approximate observed calls and the bird follows Madison at its original offset. Scene 3 now gates Denn's first spawn. Offline wipes keep the existing director and return the party within the same instance. A two-wipe test checks the entrance lock, party and boss reset with Denn engaged on the second attempt.
- **Other packet handling.** The server handles quest speech, including Golems Begone, party target marks and class attribute allocation and reset. The launcher applies the new `PhysicalBonus` migration. ContentBonus uses the captured 16-byte size and a fixed offline role sample. It grants no roulette rewards.

**Remaining client checks.** Confirm battle-log visibility for player and companion kills. Check duty entry, movement through triggers, cast interruption, wipe, re-entry and exit. Verify attributes after switching jobs and logging back in. Quest 67191 now has a prerequisite script. Check the Golems Begone speech prompts and both NPC responses in the client.

### Combat and rewards follow-up

- **Tam-Tara enmity.** The 11 adds in Galvanth's three waves all had the boss's current target in Create. All 11 first appeared at 100 on the recording client's HaterList, then 10 fell below 100. The display is relative. These packets do not specify an absolute initial hate amount. The offline simulation gives a companion two points and its owner one for combat and kill credit. Ties keep the incumbent. A transfer preserves the attack timer. A virtual party member's healing now includes the same engaged enemies as the owner's.
- **Sohm Al.** The boss timelines use 120,175, 141,075 and 172,425 HP. Attack schedules approximate observed action results. Myath's six uses of 3805 targeted two types of slime. Name 3796 preceded 3808 by five seconds twice, and 3797 preceded 3809 by seven seconds four times. Both waves spawned four slimes. The local thresholds, positions, fallback damage, party responses and repeat intervals are estimates. Raskovnik and Tioman still approximate helper attacks through boss actions.
- **EXP.** The three source-linked boss awards at +50% imply approximately 30,113, 46,640 and 83,158 base EXP. Match layouts to avoid awarding Tioman's EXP for a wing. Source-linked trash samples cluster around 2,663. Status EXP bonuses are separate from configurable rates. The captures do not establish the recorded player's individual sources of bonuses. Chopper's 1,111 base is inferred from coffer 4066091 appearing two seconds before the 2,444 award at +120%. Leave the unidentified 805 award unassigned.
- **Treasure.** In the three Sohm Al boss coffers, the 88-byte LootItems packet contained two items, followed by two LootRight packets and OpenTreasure. The observed pairs were 11190/12381, 11154/12390 and 11151/11184. Independent pools reproduce these combinations. Pool boundaries and uniform weights are estimates. Side coffer 5787403 also yielded 11164. Tam-Tara coffer 4108247 uses the sole observed item, 3778. No-winner LootResult packets use 0xE0000000. The final byte field at offset 12 is treated as the winning roll only for a valid winner.
- **Transitions.** Instance and solo-battle zoning use the shared 0x0A flags. Login keeps its own flag and both movement decoders remain enabled. The client can send WARP_REPLY before FINISH_LOADING during same-zone transfers. FINISH_LOADING remains the completion point. Check movement, collision, death and re-entry with the live client before changing any other flag bits or interpreting 0x330.

### Starter dungeon follow-up

Run `python tests/xiv_offline/auditStarterDungeons.py` from Sapphire to check layout identity, level, HP and coverage of observed action IDs against the exported actor rows. It covers 17 Sastasha layouts, 72 Tam-Tara layouts and five Copperbell layouts. Repeated creates count once. This checks definitions only. The offline encounter suite also exercises live actor creation, targeting, resets and rewards.

- Sastasha distinguishes roaming dogs by base and layout. Base 1065 has 905 HP except for layout 4125434 at 319 HP. Base 1066 retains 1,068. Profiles apply before the first Create packet. The Sastasha combat profiles use three-second auto-attacks where weapon swings are enabled, matching the typical logged spacing. In `df_sastasha_final_fight_exit` the first two 722 results were eight seconds apart. The two 556 casts started 43 seconds apart and lasted 3.2 seconds each. The repeating schedule approximates those observations. Ripple summons remain HP-driven.
- Galvanth reuses layout 2029064 for a fresh tethered imp in each wave. Layout 2029065 joins the last wave. Only a defeated tether can be reused this way. The other adds can survive into the next wave.
- The full Tam-Tara recording has 11 CreateTreasure packets for nine layouts. An OpenTreasure for 2350008 is followed immediately by a GameLog for one potion (4551) without LootItems or LootRight. The offline opener receives it. Layout 4108247 keeps the observed 3778. Layouts 2350006, 2350009 and 4108248 were never opened. Their shared equal-weight equipment pool uses the [FFXIV Info open area listing](https://www.ffxivinfo.com/dungeons/the-tam-tara-deepcroft). The individual assignments and weights are estimates. Unopened coffer time counts down from creation and can reach zero without removing the coffer. A roll starts its own five-minute timer.
- The Copperbell entry clip adds roaming layouts 4023381 and 4023431 to the three known gatekeepers. Profiles apply 1,239 HP to roaming enemies of the same two bases. The clip does not establish boss HP, ability timings or EXP. Hostiles in all three starter duties use Create active type 3. Madison's parrot uses type 1.

### Sastasha Normal

Twelve archived FF Logs reports from October 2019 to September 2021 cover territory 157. Eight include cast starts. Use the other four for HP and damage events only. Timings are relative to the enemy's first logged event. The reports postdate patch 3.3, so keep directly observed 3.3 HP when values differ.

- [Chopper](https://www.fflogs.com/reports/WXF9c1NqpJrfH7tB#fight=209) has 3,828 HP. In eight pulls the first Charged Whisker began at 61-67% HP, the second at 28-40%, and three pulls showed a third at 11-18%. The three 3-second casts now use estimated HP triggers below 67%, 40% and 18%. A cast already in progress delays the next trigger.
- [Captain Madison](https://www.fflogs.com/reports/fDVBwJaxpHhMzbr9#fight=5) starts both encounters with 4,785 HP. All twelve first encounters end near 50%. Eleven second encounters end at 18.5-20.0%, with one larger hit taking him to 12.8%. Keep the hound release at half HP. Fast Blade is infrequent in the first encounter and recurs roughly every eight seconds in the second, with longer gaps around Sandslinger. The latter repeats about every 24 seconds. The four hounds have 269 HP each.
- [Denn](https://www.fflogs.com/reports/yYkqcpT4MAzXNDBW#fight=211) has 5,869 HP. The first True Thrust usually comes around seven seconds and the first Hydroball starts at 18.8-20.4 seconds. The 3.3 capture supports a 43.5-second loop and 3.2-second warning with the result at 3.5 seconds. The [longer archived pull](https://www.fflogs.com/reports/gN97Y3A8QMrBPGDq#fight=25) has Hydroball gaps of 46.8 and 46.2 seconds. Thrust slots around Jumping Thrust are approximate.
- Uninterrupted grates can release 315-HP guards. The last two waves in the long pull began 15.9 seconds after Jumping Thrust. A 16-second countdown from the latest threshold models that window. The first release was only 11.6 seconds after a delayed thrust. Overlap handling and grate assignments are inferred. An interrupt covers the pending wave. A later wave can reuse a grate. Each layout supports one live guard. Guards open with Ambuscade, then use Water Cannon after about 14 seconds and every 12.5 seconds thereafter.
- [Reef enemies](https://www.fflogs.com/reports/QND6yjFLrYZGwmXJ#fight=16) use the observed opening delays and approximate repeat intervals. Each run has exactly seven 24-HP Shade Seekers, matching the seven placed on the map. The clams summon 80-HP Seekers. Numbing Tendrils starts below half HP. Feeding Frenzy can occur well above half HP. The long pull shows Gutripper near death and Overpower on the gate guard. The two early dogs and the first dog after Madison's second retreat use 905 HP. The last uses 319, matching the layout-specific 3.3 capture. Assignment follows route order since the reports identify instances by base and sequence.
- Water Cannon (555), Gutripper (865) and Overpower (1005) have empty effect rows. Use estimated potency only in these timelines. The long pull shows 12 damage for Water Cannon against a median guard swing of 8. [Gutripper](https://www.fflogs.com/reports/qYZ2dj13RMFvnymB#fight=2) hit for 58 against a median swing of 23. Scaling a 110-potency swing gives estimates of 165 and 275, respectively. A [second Gutripper hit](https://www.fflogs.com/reports/fDVBwJaxpHhMzbr9#fight=5) for 103 illustrates the uncertainty. The samples show the 4-second Overpower cast but no landed damage, so its 160 potency is provisional. The tests require all three to damage a level-15 target.

### Copperbell Mines boss coverage

The target is the original ARR dungeon. The entry capture ends before the bosses. The [2013 guide](https://www.gameskinny.com/tips/ffxiv-copperbell-mines-guide-part-1/) and the linked run give the sequence of mechanics. Exact HP, damage, wave composition and repeat intervals remain estimates.

- [The Screaming Dark](https://www.youtube.com/watch?v=hK1rXlflsdM&t=379s) starts with weak spriggans and Flambeaux before Kottos enters. A Flambeau can be killed before Self-destruct finishes. A completed cast consumes it even when it is the last enemy in the pack.
- [Ichorous Ire](https://www.youtube.com/watch?v=hK1rXlflsdM&t=628s) splits each large or intermediate slime inside a blasting cap's explosion into two smaller ones. Three well-placed explosions yield eight vulnerable slimes. A partial hit can leave several sizes alive. The device remains usable while a larger piece survives. Spriggan Quenchers attack the caps.
- [Gyges](https://www.youtube.com/watch?v=hK1rXlflsdM&t=807s) breaks the first wall. [Stone Servants](https://ffxiv.guide/arr/copperbell-mines) can be intercepted on their way to the second. Both openings supply reinforcements after the second breach. Defeating Gyges ends the fight even if servants remain.

The offline route test exercises these mechanics with controlled movement, damage and clock advancement. It also checks resets, loot and the exit. A client run is still needed to verify visuals and party balance.

### The Bowl of Embers

The 20 helper creates in `df_bowl_of_embers` use layout 4126284, base 401, 445 HP, active type 1 and flag 8. The boss uses layout 4126276, active type 3 and 13,884 HP. These values now apply on spawn and reset. The recording shows twenty distinct helper actor IDs, zero parent IDs and clear visibility bytes. Sapphire allocates one server BNpc and nineteen independent client IDs for the same layout. Spawn, cast, interruption, result and deletion use the individual IDs. The eight outer plume positions come from the existing schedule. This entry clip does not show casts, so the visual effects, timing and order of emitter reuse still need a client check.

The [ARR guide](https://ffxivguild.com/ff14-ifrit-boss-guide-primals/) describes a Nail at half health, a knockback with modest damage and much more dangerous floor attacks. The [normal trial guide](https://ffxiv.guide/arr/ifrit) describes the tank cleave, Eruption and the inner and outer plume patterns. The four archived Normal fights in territory 202 agree on 13,884 HP for Ifrit, 1,780 HP for the Infernal Nail and 445 HP for the invisible helper. These reports cover 2019-2021, so timing for patch 3.3 remains approximate.

- In the [November 2019](https://www.fflogs.com/reports/VnBRPx7C6qDz9K1G#fight=99) and [January 2021](https://www.fflogs.com/reports/BCALdPNHhyzZ9WYr#fight=82) clears, Vulcan Burst comes 7.8 seconds after the opening Incinerate, and the next Incinerate follows at 15.7 seconds. Below 80% HP a fresh Incinerate leads into Eruption after 5.8 seconds. The first repeat comes 19.3 seconds later, with a 16.5-second interval in the longer [April pull](https://www.fflogs.com/reports/W4QGDVcB2pCNYKwJ#fight=58).
- Near half health the server allows four seconds for the Nail to appear. The 35-second deadline starts when it spawns. The April pull shows Hellfire starting 38.7 seconds after Nail spawn on failure. On a successful break the server starts Hellfire about two seconds later, within the observed 1.4-3.8 seconds.
- After Hellfire starts, Incinerate returns at about 7.6 seconds and Eruption at 14.4. The first four Radiant Plumes and the next eight are 8.3 seconds apart, as in the [July clear](https://www.fflogs.com/reports/8WdNhRBgKb4Hz79Y#fight=21). The 32-second final repeat and attack potencies are estimates.

A failed Nail must cause lethal Hellfire. The encounter test leaves it intact, tries to bypass it with lethal damage to Ifrit and checks the reset. The party test runs a level-20 Lancer with a Gladiator, Archer and Conjurer. The Lancer dodges floor warnings and switches to the Nail alongside the Archer. Ignoring the Nail can leave the party short of damage at the deadline. The test checks tank enmity, repeated Eruptions, Hellfire targets, both plume patterns and the exit. Script modules and the host share one party roster so the same actors appear in targeting and enmity checks.

### Early guildhests

All three Simply the Hest turn-ins open Basic Training. Clearing each guildhest unlocks the next through Solemn Trinity. Returning characters recover the next unlock from saved clears. Existing quest-specific unlocks remain available.

The `df_guildhest_roulette.pcap` entry clip shows eight pairs of level 20 enemies, each with 445 HP, active type 2 and a link range of 20. The pairs use link groups 2, 3, 5, 6, 9, 10, 14 and 15. Name 84 includes both staff model 801 and sword/shield 201/101. Only the staff users cast Cure. The clip ends before combat. The [encounter notes](duties.md#early-guildhests) distinguish estimated mechanics from the entry data. The actor audit now checks all sixteen placements and both Bowl of Embers layouts in addition to the three starter dungeons.

### Levequest journal

The [Clearing Steer follow-up](capture-audit/clearing-steer.md) compares a 4.x retry, escort and successful warp with the 3.3 sheets, event scripts and Sapphire. It includes a [packet trace](capture-audit/clearing-steer.csv) for testing the single-slot journal update, director identity, four-argument opening notice, timer and return order. The original 3.3 samples below still lack a populated leve run.

The 3.3 login captures include a 160-byte guildleve list (`0x1E4`), a 200-byte completion bitmap (`0x1E6`) and a 16-byte allowance packet (`0x15A`). The allowance packet starts with the UTC refresh boundary in seconds followed by the balance byte. New characters had zeros for both values. The server persists all three payloads per character and regenerates allowances at each half-day boundary.

The sampled logins had no active levequests. Sapphire sends the full 16-slot list after changes. A client run with a populated journal is still needed to verify active entries, difficulty and refresh behavior.

The 19 December playtest reached three kills and returned from BattleLeve scene 2 with zero arguments. The 3.3 LeveDirector script only offers the timed return when its first argument equals `LEVE_RESULT_SUCCEED` (1). Its result notice also treats zero as a failure. Sapphire now uses 1 for success, 2 for retirement and 3 for timeout. The return choice is separate. A player can decline travel and still collect the reward.

The server waits for director initialization before sending the two-argument start notice (`Notice2`, 16-byte body). A repeated sync refreshes the current objective and remaining time without replaying the opening. The notice size matches other two-argument notices in the captures. Check the leve title, level, timer, Anole Stalker counter and return prompt in the 3.3 client. The offline tests exercise the server state and the simulated scene response.

For Leves of Bentbranch (65756), the 3.3 quest script has a gap between the introduction and journal help, and another between the success dialogue and the parent reward. The [walkthrough](https://youtu.be/nTMs9Q-27XM?t=36) shows the separate leve list and [reward transaction](https://youtu.be/nTMs9Q-27XM?t=198). Sapphire nests GuildleveAssignment scene 3 between quest scenes 1 and 2, and assignment scene 5 between quest scenes 3 and 4. Quest scene 7 is the reminder. Only a new acceptance spends an allowance. Saving completion before the parent item selection prevents a second leve payout on retry.

The client row for 546 references BattleLeve 65608, pursuit rule 3. The first group consists of three level 8 Anole Stalkers (base 53, name 206). The pursuit script reads kills in AH and state/sequence in EH/EL. LeveDirector scene 2 provides the timed return. The server models the last Stalker's retreat, Frost Breath cadence, and bonus curve. The recorded +4 over-level fast clear gives 608 EXP and 188 gil before local multipliers. Further runs are needed to determine exact thresholds and rates.

The login captures do not establish active director timing, notice IDs, the scene 5 reward argument and yield, or the on-screen icons and preview totals. Confirm these in a 3.3 client session. The tests simulate the offer, journal, pursuit, return and redemption exchanges.

Tierney uses GuildleveAssignment 393217, scene 0. The 3.3 client requests a list on yield 0. The battlecraft response places the count in bits 7–15 of the first word, the reward seed in the second and pairs of leve IDs in subsequent words, high half first. Yield 1 carries the chosen ID. The server updates the journal and allowance balance before acknowledging the ID and success flag. These exchanges are based on the client interface and covered by simulated event tests. A live menu capture is still needed to confirm the presentation and reward preview.

### Solo quest battle follow-up

The [quest timelines](../data/encounterTimelines/questbattles) now cover the seven missing battles in section 3 and the five partial Conjurer and White Mage encounters. Comparing those twelve definitions with [actors.csv](capture-audit/actors.csv) gives 175 matching layouts, including allies and helpers. Each matches the recorded maximum HP and faction. Six new territory files supply the missing placements. The CSV and numbered findings below retain the original audit values.

| Battle | Entry and objective | On success |
| --- | --- | --- |
| Familiar Faces (107) | Use /lookout at the two marked locations. Protect Ronu Vanu and Alphinaud through the airship reinforcements. | Scene 5, then turn in |
| Destruction in the Name of Justice (114) | Rescue three distinct NPCs. Close the void gates and clear their surviving summons. | Scene 20, then turn in |
| A Journey of Purification (115) | Protect Eschiva and the two guards. Clear the dark sprite and its beasts. | Return to the field at sequence 3 |
| Hands of Healing (134) | Restore two wounded targets across scene 10001, then defeat the dragon and zombies. | Scene 24, then field sequence 5 |
| Heart of the Forest (76) | The destination now offers the fight. Defend the Mother Tree. | Turn in |
| Fire and Blood (109) | Fight Charibert and reinforcements with Hilda and Alphinaud. | Turn in |
| An Illuminati Incident (112) | Keep Brayflox alive through the goblin waves. The bombs expire independently. | Return to the field at sequence 2 |

Trial by Water now includes the three recorded groups and four allies. Trial by Wind and Like Mother, Like Daughter end on the taint objective. In Nature's Embrace and Seer Folly include the missing allies and timed adds. Tactical Planning already matched the captured layouts and was left unchanged.

[QuestTests.cpp](../tests/xiv_offline/QuestTests.cpp) exercises failure, cleanup, retry, actor HP, quest sequence changes, prompt cancellation, and post-duty interactions. The timeline tests manipulate HP and advance the clock. Playtest damage, skill rotations, timing and scene playback with the client. The three failure-only recordings (76, 109, 112) do not establish the final objectives or victory scenes. Their success paths are inferred. Hands of Healing uses health thresholds to approximate the observed dragon returns.

The battle tests seed active quests. The original coverage export predates the prerequisite scripts added in commit `237cfca3`. Recheck the current quest routes before using that export as a backlog.

## 1. Combat and instance movement

### Send the defeat notification before granting EXP

Across 491 defeat controls and 241 EXP controls, **all 205 EXP awards with a source actor had a matching earlier defeat** in the same capture and zone. The other 36 awards had an invalid source. The Tam-Tara run alone matched 68 of 68. Many defeats have no personal EXP award, so the two events need independent eligibility checks.

The recorded sequence is server `0x142 / 0x06` on the defeated actor, then self `0x143 / 0x07` with the enemy ID in argument four. Track the UI total separately through `0x143 / 0x2B`. In [CombatDamage.h](../src/world/Actor/CombatDamage.h), the server calls `takeDamage` before sending defeat. [Chara.cpp](../src/world/Actor/Chara.cpp) calls `die()` synchronously, [BNpc.cpp](../src/world/Actor/BNpc.cpp) grants kill credit and [PlayerMgr.cpp](../src/world/Manager/PlayerMgr.cpp) queues EXP and the UI update. The current order is reversed for this path.

- Send defeat exactly once when death is committed, before the reward callbacks. Keep the victim in range through delivery. A lethal-looking hit can still hit an invincibility or stay-alive rule.
- Check direct attacks, DoTs and virtual-party last hits, plus a kill at level cap and an invulnerable target. Confirm the recipient, victim and killer IDs, the order on the wire and the actual battle log. The captures establish order. They do not prove why the local client hid a line.
- Across defeats, 429 had matching non-sentinel arguments, 19 had an invalid first argument and a populated second, and 43 had both invalid. Do not assign every exception to periodic damage without checking the action history.

### Support both movement formats

[ClientZoneDef.h](../src/common/Network/PacketDef/Zone/ClientZoneDef.h) defines ordinary `0x19A` and instance `0x278` movement. [GameConnection.cpp](../src/world/Network/GameConnection.cpp) registers only ordinary movement. Its later `MovePvP` case prints the packet name. All **8,939** deduplicated `0x278` requests across 26 files carried 40-byte payloads. Of those, 1,821 came from the full Tam-Tara run and 2,536 from Sohm Al. The name in Sapphire is misleading for these PvE recordings.

| Last server InitZone flag in that file | Ordinary moves | Instance moves |
| --- | ---: | ---: |
| `0x0A` or `0x2A` | 0 | 8,433 |
| `0x00`, `0x01`, `0x04`, `0x20` or `0x24` | 11,048 | 0 |
| No preceding InitZone | 1,527 | 506 |

[InitZonePacket.h](../src/world/Network/PacketWrappers/InitZonePacket.h) currently emits only 0 or 1, uses the territory type for both zone fields and leaves the instance index zero. That may explain why movement still works locally. The association above does not identify which bit selects the format. Do not copy recorded session-specific zone IDs.

1. Instrument one local duty entrance, wipe, re-entry and exit. Record the outgoing InitZone flag, movement opcode, size and resulting server position.
2. Add a separate 40-byte decoder and share the position update logic in [PacketHandlers.cpp](../src/world/Network/Handlers/PacketHandlers.cpp). The declared current position starts at payload offset 16 instead of 12. Keep predicted coordinates separate.
3. Verify cast interruption, range triggers, follower movement and wall collision with both layouts. Only then test changes to instance flags.

## 2. Encounter corrections

The following six layouts in the actor export have a nonzero, explicit timeline HP value that disagrees with a matching layout. Five are combatants. The sixth is a helper.

| Encounter and layout | Local HP | Recorded max HP | Evidence and recommendation |
| --- | ---: | ---: | --- |
| [Copperbell gatekeepers](../data/encounterTimelines/dungeons/copperbell/Gatekeepers.json) 4021731–4021733 | 320 each | **1,239 each** | `df_register_enter_copperbell` shows all three. Update the three actors and assert their HP on spawn and reset. The entry clip does not establish boss balance. |
| [Madison's first guards](../data/encounterTimelines/dungeons/sastasha/Madison.json) 3981887 and 3981888 | 905 each | **1,068 each** | `df_boss_unsealed_loot` shows both. Keep the second encounter separate until its exact layouts are confirmed. |
| [Ifrit helper](../data/encounterTimelines/trials/IfritNormal.json) 4126284 | 100 | **445** | `df_bowl_of_embers` has 20 creates for this helper layout with flag 8. Compare helper visibility, parent identity and subactor handling first. This says nothing about the Infernal Nail's HP. |

**Keep the matching values.** Chopper 3,828, Madison 4,785, Denn 5,869 and Ifrit 13,884 agree. Denn's clip has 21 results for action 871, six for 722, three for 834 and two for 556. A short run cannot exclude a less frequent skill. All 28 matching explicit Tam-Tara timeline rows agreed with the observed HP. Other rows include roaming mobs and reused spawn layouts.

**Sastasha EXP needs a better model.** [MonsterRewards.h](../src/xiv_offline/MonsterRewards.h) splits the sheet total into fixed shares. `df_sastasha_final_fight_exit` links 7,332 at +120% to Denn, implying about **3,333 base EXP**. The separate 3,400 award has no enemy source. The 805 at +120% in that clip and 2,444 at +120% in `df_boss_unsealed_loot` imply roughly 366 and 1,111. Their spawn identities are absent from these fragments. Keep those two as test leads. Avoid assigning the latter to Chopper based only on the filename.

**Separate rates from bonus reporting.** [PlayerMgr.cpp](../src/world/Manager/PlayerMgr.cpp) always writes zero for the bonus percentage. The captures include many rates, even within a duty. Model earned bonuses separately from server multipliers and test local zero-bonus behavior. [QuestMgr.cpp](../src/world/Manager/QuestMgr.cpp) already passes the actual quest award to [OfflineParty.cpp](../src/xiv_offline/OfflineParty.cpp). Kill EXP uses a separate rate and requires follow mode, a living visible member in the same territory, and distance at most 30. Quest credit skips those proximity and life checks but still requires membership. The retail captures cannot establish the intended rules for virtual companions.

## 3. Quest battles and additional duties

[QuestBattle::init](../src/world/Territory/QuestBattle.cpp) fails when the script leaves its timeline empty. Seven recorded battles have C++ files without timeline setup. Four have full-run recordings and three have failure recordings. The local quest coverage export also lists the parent scripts of six of these seven as unloaded. Check the quest path as well as direct duty entry.

| Battle ID | Local script or battle name | Capture stem | First implementation target |
| ---: | --- | --- | --- |
| 107 | Familiar Faces | `quest_instanced_battle_full7` | Entry, waves and victory |
| 114 | Destruction in the Name of Justice | `quest_instanced_battle_full8(blizziv)` | Black Mage battle and reward handoff |
| 115 | A Journey of Purification | `quest_instanced_battle_full9(whmthing)` | White Mage objectives and allied NPCs |
| 134 | Hands of Healing | `quest_instanced_battle_full10(whmhandsofhealing)` | Phase changes and success scene |
| 76 | Heart of the Forest | `quest_instanced_battle_failed.pcap`, `quest_instanced_battle_final_cutscene` | Failure, retry and scene handoff. Parent quest 66620 is loaded. |
| 109 | Fire and Blood | `quest_instanced_battle_failed2` | Initial encounter and loss conditions |
| 112 | An Illuminati Incident | `quest_instanced_battle_failed3` | Entry, objectives and failure cleanup |

**Existing solo battles need a second pass.** Counts below compare distinct positive, director-owned battle NPC layouts against explicit BNpc entries in the corresponding [quest timelines](../data/encounterTimelines/questbattles). They include allies and helpers. Review unmatched layouts individually before adding enemies. A JSON HP value of zero uses the runtime default.

| Battle | Recorded layouts | Present by exact ID | Capture suffix after `quest_instanced_battle_full` |
| --- | ---: | ---: | --- |
| Wind Trial | 6 | 2 | none |
| Trial by Water | 16 | 3 | 2 |
| Like Mother, Like Daughter | 14 | 3 | 3 |
| In Nature's Embrace | 6 | 3 | 4 |
| Tactical Planning | 10 | 10 | 5 |
| Seer Folly | 12 | 3 | 6 |

Start with [Trial by Water](../data/encounterTimelines/questbattles/TrialbyWater.json). The timeline ends after two stags and one sprite. The capture shows nine 606-HP stags, three 146-HP sprites and four allied layouts, with 12 recorded defeats. Reconstruct the groups and NPC involvement from spawn times and action sources before changing its completion trigger.

**The largest untapped recording is Sohm Al.** `full_cap_00001_20160703152231.xml` visits territory 441 with director `0x80030025`, instance 37. [SohmAl.cpp](../src/scripts/instances/dungeons/SohmAl.cpp) registers scenery but has no encounter progression. The recording contains 134 distinct director-owned battle actor IDs, 59 layout profiles, 46 distinct action-result IDs and 67 matched defeats. The three high-HP layouts 5777779, 5777981 and 5778002 have 120,175, 141,075 and 172,425 HP. Begin with the route, arena boundaries and reset behavior, then schedule each boss. Treat instance 37 and quest battle 37 as separate ID spaces.

The guildhest roulette file enters territory 192, instance 10006. [StingingBack.cpp](../src/scripts/instances/guildhests/StingingBack.cpp) has no scripted encounter progression. Its 16 captured layout profiles are useful for initial placement. The clip does not establish a complete fight.

## 4. Player-facing features and packet gaps

| Priority | Observed behavior | Local gap and suggested test |
| --- | --- | --- |
| High | `quest_say_progression_noughts_and_crosses` sends `0x1C9` with handler 67192, say ID 0, followed by an event scene. | [EventHandlers.cpp](../src/world/Network/Handlers/EventHandlers.cpp) defines `startEventSayHandler`, but [GameConnection.cpp](../src/world/Network/GameConnection.cpp) never registers it. The local quest table identifies 67192 as Golems Begone and reports its script unloaded. Register the handler, validate the active objective and target, and test this quest plus an already loaded `onSay` quest. Do not rely on the filename for identity. |
| High | `target_marking` contains 15 client command `0x12D` requests covering indices 0–13 and 40 target controls `0x144 / 0x1F6`. | [PacketCommandHandler.cpp](../src/world/Network/Handlers/PacketCommandHandler.cpp) immediately breaks on MARKING. Implement party-scoped set, replace and clear. Test repeated index 13, a disappearing target and a party change. Avoid assuming a one-to-one response count. |
| High | Both `point_reallocation` captures use item 5881. Self control `0x1C` and BaseParam follow, then client command `0x135` and self control `0x1D`. | PHYSICAL_BONUS is in the command-name function only. Check reset item handling and validate the point budget against class and level. Recompute stats and verify persistence after job change and relog. The samples show two different allocations. |
| Medium | Nine attunement clips and the Dravanian Hinterlands completion clip include `0x143 / 0xA4`, followed by `0x142 / 0x94`. | Sapphire names UnlockAetherCurrentMsg but no matching world sender was found. Implement per-character progress, duplicate protection and quest-granted currents. Verify flight availability before and after the last current and after relog. The second control also occurs elsewhere. Its semantics need confirmation. |
| Medium | All 11 observed `0x311` ContentBonus payloads are 16 bytes. | [ServerZoneDef.h](../src/common/Network/PacketDef/Zone/ServerZoneDef.h) declares eight role bytes. [CFHandlers.cpp](../src/world/Network/Handlers/CFHandlers.cpp) queues the blank packet. Compare the serialized size, map the meaningful fields and zero unused bytes. Do not replay variable trailing data. Keep UI availability separate from awarding a roulette bonus. |
| Medium | `0x330` occurs 73 times in 39 files, 68 times after a zone initialization in the same file. WARP_REPLY `0xCE` occurs 12 times and party teleport answer `0xCB` once. | No active command cases. Trace against FINISH_LOADING, director readiness and [WarpMgr.cpp](../src/world/Manager/WarpMgr.cpp) before changing transfer timing. Include same-zone teleport, rejected invitations, duty exit and a repeated reply. The meaning of `0x330` comes from a commented-out name and remains provisional. |
| Medium | `market_board_wishlist_eikon_ring_of_healing_add_show_remove` contains add, fetch, remove, fetch with server replies. | No zone registration for `0xDA` or `0xDB`. The registered `0xE4` handler in [PacketHandlers.cpp](../src/world/Network/Handlers/PacketHandlers.cpp) is empty. Test list persistence and a genuinely empty result after removal. |
| Lower for offline play | Three duty exit clips send MVPRequest `0x26E`. Party Finder count/search/list account for 151 client packets. Free Company requests include hierarchy, activity and actions. | Decide which services should have local behavior. Prefer a correctly shaped empty or unavailable response for unsupported network features. Verify that menus close and duty exit never waits on commendations. |
| Separate feature work | `retainer_summon_gil_view_class` shows eight RetainerData packets, RetainerList, scene yields and inventory batches. `delivery_service_open` asks for letters. `potd_showslots_reset_progress` has two 224-byte server `0x35A` payloads. | GetRetainerList and GetLetterMessage lack zone registrations. Retainers also need the bell event and storage transactions. Treat `0x35A` as a candidate for the Palace save-slot UI. The capture does not establish a dungeon implementation. |

## 5. Scope and interpretation

All 215 XML files parsed. They contain 425,210 PacketEntry records. Four queue files are empty and `regular_login_screen` contains one non-IPC entry. Eight additional files repeat nonempty packet streams, including two Sastasha exports and six orchestrion copies. The summary uses **202 distinct IPC-bearing streams** and **411,167 segment-type-3 packets** (31,486 client, 379,681 server). Separate clips can still overlap. Counts describe the sample, not the frequency of problems in normal play.

- Files were grouped by a digest of the ordered raw packet bytes. The index retains each original filename. Per-file counts include duplicate exports. Files ending in `.pcap` in the text also have an `.xml` extension.
- The packet index compares numeric IDs with the active [client](../src/common/Network/PacketDef/ClientIpcs.h), [server](../src/common/Network/PacketDef/ServerIpcs.h) and [control](../src/common/Network/CommonActorControl.h) enums, zone registrations and command cases. Client command and server actor-control rows are subsets of the top-level rows. Do not sum them twice.
- Of 69 observed client IDs, 21 lacked a direct zone registration. Of 36 observed client commands, 12 lacked a switch case. There were 182 server IDs and 162 control IDs, with 20 and 66 respectively lacking an active enum name. These totals are triage filters. Chat shares numeric IDs with zone traffic, including `0x64` and `0x65`. A named or registered packet can still have an empty implementation.
- The actor table groups 358 profiles by territory, director low word, positive layout, name ID, base ID, level, HP, battalion and spawn flag. It covers selected duties and quest battles. It excludes out-of-zone material, unplaced actors and unrelated high-level visitors in the entry clips. Boss fragments without InitZone use their Sastasha context. Repeated creates can reflect visibility or reused layouts. Actions count observed `0x146/0x147` results after a matching create. They do not measure cooldowns. An empty field means the cross-check found no corresponding observation or explicit timeline entry.
- No raw captures, chat contents or player identifiers are included. No server, character or runtime data was changed for this audit. Findings compare the supplied files to source and local coverage reports. No live client replay was performed.
