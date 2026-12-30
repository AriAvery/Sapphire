# Duty Finder and instance progression

## Adding a duty

1. Check the 3.3 sheet links. A registration carries a territory type. Look up `TerritoryType.ContentFinderConditionId`, then `ContentFinderCondition.InstanceContentId`. Check the reverse link through `InstanceContent.TerritoryType`. Using the condition row as the instance ID happens to work for some dungeons, but fails for trials.
2. Add the full quest row ID, instance content ID, unlock sequence and post-clear sequence to [dutyQuests.json](../data/dutyQuests.json). Quest storage uses the low 16 bits. A post-clear sequence of 255 makes a quest ready for turn-in. The quest script still owns dialogue and turn-in.
3. Implement encounter mechanics in [timelines](encounters.md). Set the instance state to `DutyFinished` on actual success. Only bound participants receive credit. Never give completion for an exit or a wipe. First-clear rewards use the beginner bonus fields. The sheet totals include other sources of experience and gil.
4. Extend [the duty suite](../tests/xiv_offline/DutyFinderTests.cpp). Check eligibility before the unlock, after reaching the objective, after a clear and after loading saved flags. Exercise an interrupted transfer and return to the original zone.

| Duty | Territory | Finder condition | Instance | Quest | Unlock ÃƒÂ¢Ã¢â‚¬Â Ã¢â‚¬â„¢ clear |
| --- | ---: | ---: | ---: | --- | --- |
| Sastasha | 157 | 4 | 4 | 66211, legacy 65781 | 3 ÃƒÂ¢Ã¢â‚¬Â Ã¢â‚¬â„¢ 255 |
| Tam-Tara | 164 | 2 | 2 | 66213 | 2 ÃƒÂ¢Ã¢â‚¬Â Ã¢â‚¬â„¢ 255 |
| Copperbell | 161 | 3 | 3 | 66196 | 3 ÃƒÂ¢Ã¢â‚¬Â Ã¢â‚¬â„¢ 4 |
| Bowl of Embers | 202 | 56 | 20001 | 65879 | 4 ÃƒÂ¢Ã¢â‚¬Â Ã¢â‚¬â„¢ 5 |

Each row uses ContentMemberType 2, one party of four. The four duties have no item level cap. The initial scope excludes alliance matchmaking, roulette bonuses, backfill, minimum item level mode and loot rule overrides.

## Dungeon progression

The entrance object sets the party's starting position. For facing, the server first looks within eight yalms for a player PopRange linked to the duty territory in Level, or a content PopRange. This uses the layout rotation without moving the group off the starting pad. Toto-Rak uses 1356465 and Haukke Manor uses 3633045.

The Navel has no entrance PopRange in the 3.3 layout. Trials without one face the opening arena. For a winding route, the server looks about ten yalms along the path to the first objective. If a gate blocks that path, a nearby entrance trigger can indicate the approach. Companions copy the leader's heading when they spawn.

`data/encounterTimelines/dungeons/<dungeon>/route.json` lists the objectives in order. A step can wait for one encounter, several independent encounters, or every named instance object in any order. Layouts are reserved when the instance loads. Each fight starts when its step becomes available. Completed objectives and shortcuts survive a party wipe. The exit and clear credit become available after the last step. Sastasha keeps its existing director script and uses the treasure section alone.

Version 31 encounters can declare ordered `waves`. A wave without a source waits for the current required group to fall. An HP wave lists an initial source, a percentage and dormant actors. Only the listed protectors grant immunity. A device wave spawns a charge followed by any guards. The source must be in range when the detonation cast finishes. Required fragments count toward completion. Resets clear timers, adds and protection.

* In Tam-Tara, defeat the ritual groups and soulcounters, collect the rosary, open the barrier and disable all four orbs. During Galvanth's fight, kill the imps to break immunity.
* In Copperbell, pick up the first tiny key where the spriggan copper copper dies. The coblyns do not carry it. Kottos drops the second key where he falls. Use each key on the next sealed blasting door.
* Board the lift and pull the lever inside. The gates reopen after about ten seconds. The outside lever calls the lift if it is on the other floor. If it is already there, the outside lever boards you and lets you off beyond the opposite gate.
* In shaft B4, collect the two ground pickups near (10.8, 8.0) and (12.3, 8.2). The Stonehauler can be alive. Load the powder chamber, then use the blasting device.
* After the second lift, each side shaft's blasting cap drops one pinch where it dies. Collect each drop separately. The last two pinches are ground pickups before and after the Ichorous Ire fight.
* Clear the sifters and flambeaux to bring out Kottos. At Ichorous Ire, keep the slime near the blasting cap and kill the spriggan quencher before it destroys the cap. A missed or destroyed cap can be replaced. After three successful blasts, kill the fragments.
* Gyges breaks the first wall with three strikes. Intercept the stone servants as they cross to the other wall, or focus on defeating Gyges to finish the duty.

The offline equipment pools live in `data/lootTables/dungeons`. Each equipment coffer rolls its pool once. Both Ire coffers currently use the same pool. Pending rolls belong to the instance. The player chooses Need, Greed or Pass through `!loot`. The offline roster contributes only eligible upgrades. The server and launcher share the automatic equipment ranking. This implementation assumes a single connected owner.

The server tests exercise route progression with simulated kills, object events, missed blasts, resets, completion and treasure. Live verification should cover lift landing positions, door collision, combat pacing, visual effects and director objectives. HP, action timings and drop weights are tuning data.

## Early guildhests

Several duties share a field map. The object named `Entrance` determines where players start and return after a wipe. Enemy Strongholds uses layout 4138489, Stinging Back uses 4138602, All's Well uses 4138622 and Flicking Sticks uses 4138434. Under the Armor shares the last map and uses 4138424. Keep other entrance objects on those maps under distinct names. The route tests check the selected layout and both spawn paths.

The three regional versions of Simply the Hest (65594ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“65596) open 10001. Each clear through 10013 opens the next entry. Duty Finder still applies its usual level and party checks. The independent quest unlocks for 10004 and 10009 remain intact.

| Instance | Objective |
| --- | --- |
| 10001 | Clear both patrols and defeat the elder goobbue. |
| 10002 | Defeat [Bockman](https://ffxiv.consolegameswiki.com/wiki/Under_the_Armor). Avoid the frontal attack. Surviving skeletons and the mage leave when he dies. |
| 10003 | Clear the hatchlings, hog and rear ambush, then operate the first lever. Defeat the spriggans and use the second lever to reach [Ledgeleaper](https://ffxiv.consolegameswiki.com/wiki/Basic_Training:_Enemy_Strongholds). |
| 10004 | Weaken the gil turtle, kill the sprite and lure the turtle to the herb patch. |
| 10005 | Pull the [Toxic Battrap](https://ffxiv.consolegameswiki.com/wiki/Pulling_Poison_Posies) out of poison. The pool stays in place until the next one appears. |
| 10006 | Separate the [Redbelly patrols](https://ffxiv.consolegameswiki.com/wiki/Stinging_Back) before attacking Swarmpoint. He calls surviving enemies and summons reinforcements. Interrupt staff-wielding Chanters to prevent heals. |
| 10007 | [All's Well that Ends in the Well](https://ffxiv.consolegameswiki.com/wiki/All%27s_Well_that_Ends_in_the_Well) uses the four linked packs in go007. Briaxio calls five reinforcements as HP falls. Defeating Briaxio ends the fight even if the creatures survive. Watch for Silence, Pacification and Paralysis. |
| 10008 | [Flicking Sticks and Taking Names](https://ffxiv.consolegameswiki.com/wiki/Flicking_Sticks_and_Taking_Names) uses the go008 path, three breakable barricades and fixed bomb positions. Defeat each group to advance. Stikflix increases the number of simultaneous circles as HP falls and throws one larger bomb at low HP. |
| 10009 | [More than a Feeler](https://ffxiv.consolegameswiki.com/wiki/More_than_a_Feeler) ends on Toxic Tamlyn's defeat. Destroy stale bubbles before they hatch into Rotten Jams. Acid bubbles burst on a timer in place of terrain collision. |
| 10010 | [Annoy the Void](https://ffxiv.consolegameswiki.com/wiki/Annoy_the_Void) starts with three blue flames. Each dead hound leaves another at its position. Extinguish every flame to remove Buso's single Damage Up effect. Defeat Buso and the hounds to finish. |
| 10011 | [Shadow and Claw](https://ffxiv.consolegameswiki.com/wiki/Shadow_and_Claw) brings in an invulnerable eye and reinforcements as Shadowclaw loses health. |
| 10012 | [Long Live the Queen](https://ffxiv.consolegameswiki.com/wiki/Long_Live_the_Queen) has two opening groups and two waves during the last fight. Watch for Self-destruct. |
| 10013 | [Ward Up](https://ffxiv.consolegameswiki.com/wiki/Ward_Up) gives the party 25 seconds from the first Camio death to bring down all five before they revive. Also defeat the gargoyle. |
| 10014 | [Solemn Trinity](https://ffxiv.consolegameswiki.com/wiki/Solemn_Trinity) sends four waves against the relics. Pull the enemies away from them. |

Neither level 25 fight appears in the supplied captures. The client layouts supply levels, linked groups and positions. The route order, debuff actions, reinforcement order, bomb selection and combat tuning are approximations. The [live client checks](capture-audit.md#21-december-live-client-checks) confirmed the local first and repeat payouts with scripted clears. The [22 December run](capture-audit.md#22-december-live-client-checks) confirmed the first barricade can be attacked from the stairs and opens when destroyed. Both upper barricades took damage. The server logged volleys of 3, 6, 9 and 12 bombs, then one large bomb with boss HP staged. During the [continuous retest](capture-audit.md#22-december-route-and-service-retest), the server cleared the opening two groups at the entrance. The player and three guests then passed all three gates and defeated Stikflix without further intervention. An outlaw stalled on the stairs until the player advanced. The opening lookout reset still needs a clean run.

The guildhest capture covers the approach to Swarmpoint. Other HP values, skill choices, wave thresholds, Cure potency and poison timing are estimates. Ledgeleaper releases the four local yarzons in two groups at HP thresholds. Boulder destruction is not animated. The poison pool uses an existing ground effect. There are no new chests or roulette rewards.

### Guildhest completion rewards

The installed 3.3 GuildOrder sheet contains the payouts for all 14 guildhests, indexed by instance ID minus 10000. Their generic InstanceContent reward fields are zero. The server uses the first pair of EXP and gil values as the full first payout and the second pair for repeats. The first pair is treated as an inclusive total pending a recorded clear.

| Level 25 duty | First EXP | First gil | Repeat EXP | Repeat gil |
| --- | ---: | ---: | ---: | ---: |
| All's Well that Ends in the Well | 10,280 | 2,800 | 2,060 | 140 |
| Flicking Sticks and Taking Names | 10,710 | 2,920 | 2,140 | 140 |

[Patch 2.2](https://na.finalfantasyxiv.com/lodestone/topics/detail/250fa2fc9b3709d18dca7ee733c851473cb34da5) assigns bonuses by class. Jobs sharing a class share the claim. The GuildhestBonuses migration adds a bit mask to each characlass row, independent of character-wide duty unlocks. Existing saves start with no bonuses claimed because the earlier server awarded zero. The completion guard prevents duplicate payment within the same instance.

## Client evidence

Static inspection of the local 3.3 IDA databases. Addresses are virtual addresses in the analyzed builds. The DX9 executable has MD5 `d1250f062d15c36a1449d46b9bacf63b` and DX11 has MD5 `719d9a64ab7f9630ad6d4e631383dbd5`.

| Query | DX9 entry ÃƒÂ¢Ã¢â‚¬Â Ã¢â‚¬â„¢ reader | DX11 entry ÃƒÂ¢Ã¢â‚¬Â Ã¢â‚¬â„¢ reader |
| --- | --- | --- |
| IsInstanceContentUnlocked | 8FFE30 ÃƒÂ¢Ã¢â‚¬Â Ã¢â‚¬â„¢ E31320 | 14062DAE0 ÃƒÂ¢Ã¢â‚¬Â Ã¢â‚¬â„¢ 140C9DF10 |
| IsInstanceContentCompleted | 8FFEC0 ÃƒÂ¢Ã¢â‚¬Â Ã¢â‚¬â„¢ E2CAD0 | 14062DB80 ÃƒÂ¢Ã¢â‚¬Â Ã¢â‚¬â„¢ 140C98940 |
| IsContentFinderUnlocked | 901230 ÃƒÂ¢Ã¢â‚¬Â Ã¢â‚¬â„¢ E2B3C0 | 14062F2B0 ÃƒÂ¢Ã¢â‚¬Â Ã¢â‚¬â„¢ 140C96B20 |
| Bit lookup | E27DF0 | 140C92A70 |

DX9 E27F00 reads unlocks at CharaPc +2360 and E27F90 reads clears at +2294 (decimal). Each array occupies 66 bytes. The general finder check scans the unlock banks. For an ID in a bank, subtract its first ID and use the low bit first within each byte. The banks have padding between the used ranges.

| Instance IDs | Byte offset | Bank size in bytes |
| --- | ---: | ---: |
| 30001ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“30038 | 0 | 28 |
| 1ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“46 | 28 | 18 |
| 10001ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“10014 | 46 | 10 |
| 20001ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“20042 | 56 | 6 |
| 40001ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“40012 | 62 | 2 |
| 50001ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“50005 | 64 | 2 |

DX9 F3EDAC and F3EDDE dispatch 0x2E2 to E4DE30 (clears) and 0x2E3 to E4DF10 (unlocks). The incremental actor controls at E5D939 and E5D9A6 use 0x82 and 0x83 respectively, with the instance content ID and a value of 1 to set the bit. The migration stores both arrays on each character. Login also reconstructs flags from active and completed quests for older saves.

| DX9 routine | Packet or lookup |
| --- | --- |
| ADB670, 85F890, E25E60 | InstanceContent +104 gives the territory. TerritoryType +36 gives the finder condition. |
| 860770, E9FA20 | 0x1F9 carries a 16-bit territory at payload offset 0. For 0x1FD the five 16-bit territories begin at offset 10. Options occupy bytes 4ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“8, including undersized at byte 6. |
| E9FBA0 | 0x1FE carries a random content type in byte 0. |
| E9FCE0, E9FC60 | 0x1FB carries a single response byte. Zero accepts, 1 or 2 declines. 0x1FC cancels registration. |
| E9FDE0, E9F930 | Registration update kind 0 uses value 2 for class and value 3 for flags. Status includes tank, damage and healer counts. |
| EA0160 | 0x339 reads the party size, territory and match flags at offset 12. Bits 0x20 and 0x40 identify undersized and own request. |
| EA03A0 | 0x2E4 uses update kind 0 for entry and 5 for departure. |

## Offline policy and verification

Only the owner has a connection. The match reserves one place per selected combatant and waits for a single director acknowledgement. The owner counts toward the role limits. Called companions qualify using the owner's level and their own job. The server rechecks the owner, territory and selected slots before entry. The local invitation expires after 45 seconds. Undersized parties keep level sync in this implementation.

Run `test.cmd` from XIV Offline for the server checks. For a live client check, reach the Sastasha objective, relog and inspect the unlocked entry. Decline once, then accept with a full roster. Verify the four party frames, entrance barrier, level sync, a wipe and the return point. Clear the duty and relog before turn-in. Confirm the quest objective and completed marker survive, then repeat the duty and compare rewards. Check the Bowl of Embers separately because its three ID values differ.

## Offline progression after Ifrit

The recruitment, Sylph, Laurentius, Little Ala Mhigo and boulder encounters use version 31 quest battle timelines. The scripts handle entry and quest credit. The current waves are simplified, especially allied NPC behavior and the boulder race.

| Duty | Content ID | Route | Progress |
| --- | --- | --- | --- |
| The Thousand Maws of Toto-Rak | 1 | totorak | Two fields, photocells, sticky webs, pods, Warden's Whip, Comesmites and Graffias's tail |
| Haukke Manor | 6 | haukke | Keys, gates, Claviger, Steward and Jester, Amandine, candles, handmaidens and sentry |
| Brayflox's Longstop | 8 | brayflox | Gates, Pelican, Inferno Drake, Tempest Biast, Hellbender, Queer Bubble and Aiatar |
| The Navel | 20002 | navel | Landslide, Geocrush, heart deadline, Earthen Fury and gaol rescue |
| The Navel (Hard) | 20005 | theNavelHard | Three Geocrush landings, Landslide, gaols, bombs and the heart phase |
| The Sunken Temple of Qarn | 9 | theSunkenTempleofQarn | Doom, bees, Soulstone, seals, scales and Adjudicator |
| Cutter's Cry | 12 | cuttersCry | Shifting sands, Princess, Giant Tunnel Worm and Chimera |
| The Stone Vigil | 11 | stoneVigil | Chudo-Yudo, Koshchei, Bertha cannons and Isgebind |
| Dzemael Darkhold | 13 | dzemaelDarkhold | Terminals, All-seeing Eye, Taulurd and Batraal |
| The Aurum Vale | 5 | theAurumVale | Locksmith, Coincounter, Miser's Mistress and Morbol Fruit |
| The Howling Eye | 20003 | howlingEye | Monolith cover, Razor Plumes, Aerial Blast and Eye of the Storm |

### Additional level 50 duties

| Duty | Content | Route | Progression |
|---|---|---|---|
| Amdapor Keep (Hard) | 29 | amdaporKeepHard | Anchag, Boogyman, the gargoyle room, Ferdiad |
| The Wanderer's Palace (Hard) | 30 | theWanderersPalaceHard | Three rescue pulls, Koheel Ja, defensive line, Zolool Ja, cells, Bellows, Molaa Ja Ja |
| Urth's Fount | 20027 | urthsFount | Odin, three Gungnirs and Shin-Zantetsuken |
| The Minstrel's Ballad: Ultima's Bane | 20013 | ultimasBane | Elemental phases, magitek bit, aetheroplasm and Ultima |

The 3.3 client supplies object layouts, coffer locations, NPC names, action rows and the Ultima battle placements. The other three routes use authored enemy positions checked against the ground mesh. The FF Logs report indexes supply fight order, actor identities and report-wide ability lists. They do not give per-cast timestamps. HP, phase thresholds, cast spacing, damage and loot weights are estimates. Both hard dungeons share the level 50 equipment pools used by Keeper of the Lake. Only boss coffers are enabled.

* [Amdapor video](https://www.youtube.com/watch?v=IJya2h8IJ8M&t=81s) and [fights 139 through 143](https://www.fflogs.com/reports/hdJ2W3RjkGHqFM6B#fight=139) show the boss order, Luminescence, the clone and the adds during Ferdiad. Exit Anchag's arena through the passage to the upper garden. Use the aetherial flows after Boogyman and after the fell orb. [Anchag's statues](https://www.gameskinny.com/tips/ffxiv-the-amdapor-keep-hard-dungeon-guide/) intercept Yggr between the boss and the marked player. Four hits destroy a statue. The warning uses a notice. [Ferdiad's Wild Card](https://ffxiv.gamerescape.com/wiki/Amdapor_Keep_%28Hard%29) begins with the Jesters and later the Troubadour. The ring expands from 2 to 30 yalms while protectors live. Defeating them stops the expansion. Damage resolves once after the 24-second cast in action 3183. Radius, ring appearance and 8,000 damage are estimates. Anchag's red tether and slime restraint remain open.
* [Wanderer's Palace video](https://www.youtube.com/watch?v=Urr7jp7OyUk&t=37s) and [fights 103 through 107](https://www.fflogs.com/reports/ADvF3zNrcMCthWYw#fight=103) support the burning spears, standards, idols and Bellows enemies. Rescue progress follows the three packs and two cell interactions. The 3.3 HUD counts rescued tonberries in byte 1 and opened cells in byte 3. [Soul Douse](https://ffxiv.gamerescape.com/wiki/The_Wanderer%27s_Palace_%28Hard%29) applies Doom to the selected player. Restore them to full HP within ten seconds. Slithy summons four standards and shuffles their effects once per pull. Collecting one applies Heavy, Damage Up, Fire Resistance Down or a Toad toggle. The Toad standard can cure the boss's 12-second hex. Standard Retrieval gives the boss unclaimed Damage Up. This implementation uses fixed compass positions for identification pending verification of the colored visuals. The pickup range, damage modifiers and durations are estimates. Individual fleeing NPC escorts remain open.
* [Urth's Fount video](https://www.youtube.com/watch?v=zErm7nolMRQ&t=192s) and [Odin, fight 33](https://www.fflogs.com/reports/wQR8y24DmhndbGxZ#fight=33) support Gungnir and the final cast. [Gungnir targets three players](https://www.gameskinny.com/tips/ffxiv-urths-fount-odin-primal-battle-guide/). The server warns up to three distinct participants and uses their positions three seconds later. Missing targets leave their spears at the layout positions. Once the spears die, the next warning can start 45 seconds after the last warning. At 15% the final cast takes priority. The delay and repeat interval are estimates. The 3.3 client shows Lockon 38 (gun_rain0f) on the selected players. Clear the circles when targets leave, die or reach impact, on reset and at transition. Odin uses humanoid base 882 and mount 42. The spears use base 1631. Verified visually on the disposable client.
* [Ultima video](https://www.youtube.com/watch?v=lCEPtkwVmL0&t=174s) and [Ultima, fight 17](https://www.fflogs.com/reports/2Xg4HTbW8p1qKJ3w#fight=17) support the elemental transitions, lasers and orbs. At 40% one Magitek Bit appears. At 30% [two opposing pairs](https://ffxiv.consolegameswiki.com/wiki/The_Minstrel%27s_Ballad%3A_Ultima%27s_Bane) converge on the center. [Later waves](https://primagames.com/tips/final-fantasy-14-realm-reborn-how-do-i-beat-ultimas-bane) include one short and two long pairs, then four sides of a diamond. Touch one orb to clear both ends. Players within five yalms share 3,600 damage. An unclaimed pair reaching its midpoint kills the party inside the arena. After waves one and two, respectively, two airships hit near the center and four hit the edges. Each Freefire (1515) falls from 4,000 damage at impact to 100 at sixteen yalms. The six w1fb layout objects use shp18b fall 15 (450 frames), explosion 26, crash 16 and extinct 17. Verified on the 3.3 client with a GM character. Placement of the orbs, pacing, thresholds and damage are estimates. Full bit waves, tracking green orbs, knockback and tether visuals remain open.

### Operation Archon through The Ultimate Weapon

| Quest | Content | Unlock step | Clear step | Return territory |
|---|---|---|---|---|
| Operation Archon (66572) | Cape Westwind (20007) | 4 | 5 | Western Thanalan (140) |
| Rock the Castrum (66672) | Castrum Meridianum (15) | 1 | 255 | Northern Thanalan (147) |
| The Ultimate Weapon (66060) | The Praetorium (16) | 2 | 3 | The Waking Sands (212) |

Cape Westwind uses the level 49 group trial. Rhitahtyn (4267191) opens alone. The [group trial timeline](https://github.com/Marmyte/cactbot/blob/main/docs/TimelineGuide.md) places the shield rotation at 80% HP, the gate reinforcement phase at 60% and Magitek Missiles at 40%. The two 7th Cohort Optios enter after 7.7 seconds even if damage pushes the boss into the final phase first. Defeating Rhitahtyn clears the duty.

[October 2016](https://www.fflogs.com/reports/Fbk86CpQJnVf4Tdh#fight=54) and [January 2017](https://www.fflogs.com/reports/wCKBPMZ8DyaWRAYk#fight=3) agree on 140,279 HP for Rhitahtyn and 24,057 per Optio. These pre-Endwalker values are the closest available to patch 3.3. Shield Skewer starts near two seconds and repeats 8.4 seconds later. At 80% and again at 60%, the rotation restarts with Skewer, Shrapnel Shell, Winds of Tartarus and Firebomb. The guard arrival timer runs independently. Gate of Tartarus remains in the extended opener, which the sampled parties skipped.

In [the longer December 2019 pull](https://www.fflogs.com/reports/fmhNzCPqWXJxK7rk#fight=265) the guards use Fast Blade, Shield Bash, Rampart and Fight or Flight. Companions focus the guards in prolonged fights. Killing the boss with both guards alive still works. The warning and cast use the boss position at warning time. The 15-second lead-in after 40% and 32.4-second repeat are estimates from [the September 2021 pull](https://www.fflogs.com/reports/h8qP7214rQvBWDNK#fight=19) and other longer clears. The [June 2020 damage events](https://www.fflogs.com/reports/ZvdzjHXLknh4KrcQ#fight=92) show a longer repeat interval. The historical records do not establish a fixed interval or exact damage scaling.

Firebomb leaves a four-yalm hazard at the selected player's original position. Move away from [Rhitahtyn's position when the missile warning appears](https://ffxiv.guide/arr/rhitahtyn-sas-arvina). The invisible actor 4267205 casts the 15-yalm strike there while the boss continues fighting. Companions respond to the warning and avoid active fires. The client supplies the cast length and animation impact frames. Damage, the 18-second fire duration and the 2.5 seconds between warning and cast are estimates.

The two multi-floor duties use a reduced boss route. A completed encounter with a destination transfers living party members and sets the shortcut checkpoint. Exit appears after the last fight. The routes skip vehicle travel and some intervening packs. See the [progression audit](arr-progression.md) for verification limits.

#### The Sunken Temple of Qarn (Hard)

Duty 26, territory 367, w1d8. Eleven public FF Logs report files from July 2019 through November 2021 include duplicate uploads. The three maximum HP values agree across the reports. Timing uses the start of each pull and the beginning of each cast, with the [FFXIV Online Wiki](https://ffxiv.consolegameswiki.com/wiki/The_Sunken_Temple_of_Qarn_%28Hard%29) and [Pocket Guide](https://ffxiv.guide/arr/the-sunken-temple-of-qarn-hard) for counterplay.

* [Damaged Adjudicator](https://www.fflogs.com/reports/ADvF3zNrcMCthWYw#fight=87) starts at 339,166 HP. Attack the part named in chat. The head, arm and tail each have 10,667 HP. Breaking the core leaves 220,457, 101,749 and then 16,958 HP. Kill the 2,666 HP crawlers between phases. Desert Storm starts around 5 seconds and Dust to Dust follows around 13 seconds. Leave the sand sphere before Six Fulms Under finishes.
* [Vicegerent's Head](https://www.fflogs.com/reports/ADvF3zNrcMCthWYw#fight=92) has 43,059 HP. Kill its 2,064 HP hands to release seized allies. The Warden's Verdict has a ten-second cast.
* [Sabotender Emperatriz](https://www.fflogs.com/reports/ADvF3zNrcMCthWYw#fight=94) has 59,699 HP. Sabotendash opens at 2.4 seconds, 3,000 Needles starts at 7.2 seconds and the first 100,000 Needles starts at 12.5 seconds. The [failed pull](https://www.fflogs.com/reports/ADvF3zNrcMCthWYw#fight=93) shows the full 20-second cast. Focus the boss to interrupt it. Kill the 5,083 HP Guardia first on the third cast. Avoid the Campeador's 5,000 Needles.
* [Vicegerent to the Warden](https://www.fflogs.com/reports/ADvF3zNrcMCthWYw#fight=97) has 160,096 HP. Smite of Fury opens at 5.8 seconds and repeats roughly every 11 seconds. Around half health, watch for Whispers of Ire and move behind the boss for Light of Anathema. Stun Chains of Malison and avoid the marching mummies. Four Curse of the Mummy stacks start a 13-second forced crossing that can spread the curse.

The route uses scripted transfers between groups, automatic gate progression for sphere sections, and three interactive magicked pedestals. Pack composition and placement, non-fixed damage potencies, core order, the 5% interruption threshold and mummy paths are approximations. The marchers reuse the Temple Mummy actor. The isolated test selector `XIV_QARN_HARD_TEST_ONLY=1` runs the route, mechanic boundaries, wipe resets and three level-50 party simulations. Check the client visuals and travel between pulls separately.

#### Sastasha (Hard)

Duty 28, territory 387. Ten public FF Logs report files from 2019 to 2021 include overlapping uploads. Use pre-stat-squish maximum HP and measure cast starts from combat start. The [FFXIV Online Wiki guide](https://ffxiv.consolegameswiki.com/wiki/Sastasha_%28Hard%29) and [Pocket Guide](https://ffxiv.guide/arr/sastasha-hard) describe the counterplay.

* [Karlabos](https://www.fflogs.com/reports/GhbrKzQ8gC3XwZB2#fight=19) has 123,287 HP. Impale opens at 2.9s. The first three Aqua Ball volleys hit one, two and three targets around 17, 47 and 71s. Spread to avoid overlapping Slime and cleanse it before Tail Screw. The two observed Tail Screw casts start at 24 and 79.1s, with Wild Instinct between them near 52s. Pass Prey before the claws stun the marked player. The [2019 report](https://www.fflogs.com/reports/z1yWcbdr4Bnp3VtP#fight=41) also includes two wipes.
* The [Cave Crab](https://www.fflogs.com/reports/z1yWcbdr4Bnp3VtP#fight=42) begins Crab Dribble 4.3s after its first swing and follows with Bubble Shower at 9.3s.
* [Brine](https://www.fflogs.com/reports/GhbrKzQ8gC3XwZB2#fight=20) has 138 HP. Intercept the groups of three to trigger Burst before The Giving Sea can restore 30% of a Wench or Courtesan's HP.
* [Captain Madison](https://www.fflogs.com/reports/GhbrKzQ8gC3XwZB2#fight=21) has 99,452 HP. First Scuttle varies across pulls. Keelhaul follows by about 1.2s, then Aim after another 2.1s. Focus the captain to stop the roughly 1.25s Musket shots. Kill the captors and defeat the remaining crew after he flees near 10%.
* [Kraken](https://www.fflogs.com/reports/GhbrKzQ8gC3XwZB2#fight=23) has 141,261 HP. Ink Blot starts at 3.7s, Ink Jet at 9.7s and Stranger Tides at 33.7s. Kill the 2,500 HP arms to reduce World's End. The 2,916 HP tentacles can grab players and do not increase the burst.

Pack sizes and positions, later repeats, the Musket damage threshold, grab duration and damage potencies are estimates. Brines use timed arrivals. Scuttle relocates the captain directly and Hurl releases the victim without reproducing the throw trajectory. The isolated test selector `XIV_SASTASHA_HARD_TEST_ONLY=1` covers the route and three level-50 light-party runs. Simulated players move between pulls directly, so check corridor traversal separately in game.

#### Snowcloak

Duty 27 uses the original version of the dungeon. Compare the [patch 2.4 guide](https://www.gameskinny.com/tips/ffxiv-snowcloak-dungeon-guide/) and [FFXIV Info](https://www.ffxivinfo.com/dungeons/snowcloak) with 15 public zone 371 reports from 2016?2021. The 2016 NPC IDs differ from later reports. All three boss HP totals agree across both formats.

* [Wandil](https://www.fflogs.com/reports/LTHdBgMaq46vN2yJ#fight=43) has 105,564 HP. Snow Drift starts near 8.4s, finishes casting at 10.4s and hits near 15.4s. Keep moving at impact and leave Cold Wave circles to avoid Frozen. Four stacks cause Deep Freeze. Kill the 3,333 HP Frost Bombs before they explode. Tundra reduces the safe area. It appeared at different times in different pulls, so the encounter estimates a 45% HP trigger.
* [Yeti](https://www.fflogs.com/reports/fM1ZzpWq46C3yrbQ#fight=28) has 208,350 HP. Aim Frozen Mist at 2,500 HP Spriggan Icecutters and keep the resulting snowballs out of Buffet and the Frostbound?s attacks. Strike a snowball to launch it. Repeated Mist hits increase damage from 2,084 to 10,418 and then 31,253. Save one for Northerlies around 64s. A successful interruption shortens the wait for the next cycle. [The 2016 pull](https://www.fflogs.com/reports/CAXaD7wkWfjbM2JB#fight=46) also shows the full eight-second cast.
* [Fenrir](https://www.fflogs.com/reports/fM1ZzpWq46C3yrbQ#fight=30) has 147,234 HP. Howling Moon calls three icicles. Two fire lines, then the remaining one shatters. Every second set provides cover for Lunar Cry. Stay behind the remaining icicle until the cast ends, then move out. The first Cry starts around 59s. Compare the [2016 sequence](https://www.fflogs.com/reports/CAXaD7wkWfjbM2JB#fight=50).
* The six linked packs represent enemy groups seen on the approach to each boss. Exact positions, recurring add intervals, damage tuning and the cover width are estimates. Snowball growth uses messages and three damage tiers. Virtual party assistance launches fully grown snowballs and interrupts Northerlies automatically.

#### The Stone Vigil (Hard)

Duty 25 follows Gorynich, Cuca Fera and Giruveganaus. [GameSkinny?s 2014 guide](https://www.gameskinny.com/tips/ffxiv-stone-vigil-hard-dungeon-guide/) and the [community guide](https://ffxiv.consolegameswiki.com/wiki/The_Stone_Vigil_%28Hard%29) describe the mechanics. Three public zone 365 reports supply NPC HP, casts and damage events.

* [Gorynich](https://www.fflogs.com/reports/CAXaD7wkWfjbM2JB#fight=43) has 72,283 HP. Measure from first boss damage at 101.54s in this mixed pull. Swinge, Rake, Swinge, the Lion?s Breath and Rake start at 8.57, 18.74, 29.00, 39.47 and 49.72s. Two 1,527 HP Vigil Heirs pursue the healer. Separate them from the boss before they die to avoid Haste and Damage Up.
* [Cuca Fera](https://www.fflogs.com/reports/9DA1kTxHQLBjKzqJ#fight=7) has 175,847 HP. Falling Sky opens the fight. Across six pulls Hard Stomp begins at 18.12?18.18s, Diamondback at 30.28?30.35s, and Whipstream begins near 52s. The shield lasts six seconds. The longer spin fires seven pulses about 1.38s apart. [A failed defense](https://www.fflogs.com/reports/tBrHMgmdVkzRjDN3#fight=157) records both the cannon skills and the fall of the four 40,892 HP knights.
* Use a corner Bertha to fire Iron Kiss for 3,000 damage. Select an add to aim at it. Using the gun during Hard Stomp selects Spindly Finger when ready. Each gun has a separate 30s stun cooldown. Firing into Diamondback reflects damage. The three virtual companions operate separate guns. This interaction approximates manual ground targeting and the mounted action bar.
* [Giruveganaus](https://www.fflogs.com/reports/9DA1kTxHQLBjKzqJ#fight=10) has 80,673 HP. The [second dragon](https://www.fflogs.com/reports/9DA1kTxHQLBjKzqJ#fight=11) has 47,670 HP and joins at half health. Both must die. The short pulls show Bone Shaker and Ripper Claw. The longer random pattern, phase unlocks, healing reduction and attack spacing are estimates based on the guides and 3.3 actions.
* The PC data contains no server spawn list for this zone. The corridor groups and gun locations use reconstructed positions checked against the navigation mesh. Older log actor IDs are matched by name and attack. Damage tuning, recurring Heir waves and knight behavior are approximations.

#### The Tam-Tara Deepcroft (Hard)

Duty 24 uses territory 373. Ten distinct public FF Logs event sets from 2016?2021 supplied maximum NPC HP, skill IDs and cast timings. The 2016 log uses older NPC IDs. Names, attacks and boss HP agree with the later samples. [Gamer Escape](https://ffxiv.gamerescape.com/wiki/The_Tam-Tara_Deepcroft_%28Hard%29) and the [community guide](https://ffxiv.consolegameswiki.com/wiki/Tam-Tara_Deepcroft_%28Hard%29) explain the targeting and failure conditions.

* [Liavinne](https://www.fflogs.com/reports/Fbk86CpQJnVf4Tdh#fight=4) has 66,727 HP. Quick Nock opens near 4?5s, followed by Inhumanity at 10s. Stay together and use Rotting Arrow at about 24s and 32s to clear the Best Men. Tantrum resolves around 38s. The next cycle starts about 40s after the first. Killing Best Men directly stacks Vulnerability Up. The 777 HP Best Men hit substantially less hard than Avere despite sharing auto-attack 872. The 444 HP Bridesmaids can bind their target.
* [Spare Body](https://www.fflogs.com/reports/W4QGDVcB2pCNYKwJ#fight=123) has 71,727 HP. Keep the 5,556 HP Paiyo Reiyo clear of Iron Justice and Cloudcover. Intercept spirits and then the two larger souls before their explosions reach the center. Soul Charge strengthens Spare Body. [An earlier wipe](https://www.fflogs.com/reports/W4QGDVcB2pCNYKwJ#fight=122) shows a cleave, four Spirit Bursts hitting Paiyo and Black Nebula after his death.
* [Avere Bravearm](https://www.fflogs.com/reports/Fbk86CpQJnVf4Tdh#fight=12) has 126,676 HP. Edda remains untargetable. Eyes for You starts around 4s. [Overlapping Desolation lanes](https://www.fflogs.com/reports/kMaFZyxPA71r29Cb#fight=13) and later Terror Eye circles come from the portal adds. Kill the 1,166 HP Grooms-to-be before they charge Red Wedding. The 2016 sample shows weddings at 57.8s and 110.4s. Other pulls vary.

Travel still uses the shortcut between encounters. The corridor profiles apply when those layouts are active. The simulated party checks cover the three rooms and separate failure/reset cases. Repeat intervals, wave sizes, movement, potencies and status strengths are estimates. Party messages identify Rotting Arrow and rune charges.

#### Hullbreaker Isle (normal)

Duty 23 uses territory 361. Seven public FF Logs event sets from 2019?2021 supplied pre-squish NPC maximum HP and cast sequences. These are later runs of ARR content. Times vary with the pull and how quickly players handle mechanics. The [community guide](https://ffxiv.consolegameswiki.com/wiki/Hullbreaker_Isle) and [FFXIV Info](https://www.ffxivinfo.com/dungeons/hullbreaker-isle) describe the interactions.

* [Sasquatch](https://www.fflogs.com/reports/Nw7TcJ4Wt81YyaVd#fight=48) has 61,088 HP. Browbeat precedes the first hunger phase. Chest Thump repeats about every 6.1s until feeding. Kill both 1,611 HP Smallfoot Sifakas before dropping bananas from one of six trees. [A quicker feed](https://www.fflogs.com/reports/TnvdPHY9p2zr86aZ#fight=107) brings Stool Pelt and Streak forward.
* [Sjoorm](https://www.fflogs.com/reports/Nw7TcJ4Wt81YyaVd#fight=54) has 66,171 HP. Watch for the first Surface Breach around 16?20s and four staggered Spittle Splatter casts around 29s. Save a bubble for Whirlpool around 48s. Surface Breach follows about 3.2s later. Upwell has a two-second cast.
* [Kraken](https://www.fflogs.com/reports/TnvdPHY9p2zr86aZ#fight=112) has an untargetable body. Destroy two 6,889 HP arms on each of four islands and two 18,307 HP tentacles. Stay inside the limb for the four-second Clearout. Use a waterspout to escape World's End around 52s. Seize precedes Hurl by about 4.2s.
* The [Ninki Nanka pack](https://www.fflogs.com/reports/Nw7TcJ4Wt81YyaVd#fight=51) has a four-second Hatch. A brood uses four 3,875 HP Nankas. Final Sting kills a Cieldalaes Hornet on completion.

The shortcut route still transfers the party between boss rooms. Potencies, stack strengths, bubble positions, brood size and repeat timers are approximations. The automated party check uses the shortcut and tests the boss rooms. Separate pack checks exercise Hatch and Final Sting.

#### The Lost City of Amdapor (normal)

Duty 22 uses territory 363. Fourteen archived public FF Logs event sets include [May 2016](https://www.fflogs.com/reports/dfv4ZKXGqHnBr63Q#fight=16) through 2021. HP values use maximum NPC resources. Match older IDs by name and skill set. The [dungeon guide](https://ffxiv.consolegameswiki.com/wiki/The_Lost_City_of_Amdapor) and [FFXIV Info](https://www.ffxivinfo.com/dungeons/the-lost-city-of-amdapor) describe the interactions.

* [Decaying Gourmand](https://www.fflogs.com/reports/d1NJKxybDBRWZ9m7#fight=15) has 73,450 HP. In this sample Attractant starts at 10.7s, Moldy Phlegm at 14s, Inhale at 19s, Devour at 20.9s and Spore Cloud at 24s. The next Prey cycle begins around 36s. Destroy the 3,111 HP Voracious Maw to free the captive. Avoid the Pollen pool.
* [Arioch](https://www.fflogs.com/reports/dfv4ZKXGqHnBr63Q#fight=21) has 64,838 HP. Kill the 2,889 HP Ranch Wamoura first. Renew Scale Flakes by killing new ones before the 45s scent expires. [The 2019 pull](https://www.fflogs.com/reports/d1NJKxybDBRWZ9m7#fight=18) shows Stormwind around 9s after Swoop, Plague Swipe at 20s and Eerie Soundwave at 26s.
* [Diabolos](https://www.fflogs.com/reports/Na1mhRxJdFHGwp4A#fight=51) has 106,980 HP. Graviball drops a pulsing orb. Stand close for Ultimate Terror. The 15s Ruinous Omen cast starts around 34s and repeats roughly 80s later. The [paired gates](https://www.fflogs.com/reports/d1NJKxybDBRWZ9m7#fight=21) grant a brief Voidbound window. The simulated pairs are N/E, NE/SE, S/W and SW/NW. Open the second gate with roughly six seconds left. A mismatch restores the first gate.

The sample timings vary by pull. Potencies, debuff strengths and ground durations are estimates. Scale Flakes uses the wamoura's primary threat target as a proxy for the death cone. The encounter models one active gravity orb, a fixed gate pattern announced in chat and an eight-second protection window. Native randomized symbols and the portal travel animation are not reproduced. The shortcut route is unchanged.

#### Halatali (Hard)

Duty 21 uses territory 360. Five public FF Logs event sets span October 2016 through February 2021. HP comes from NPC maximum-resource readings. The [2016 run](https://www.fflogs.com/reports/CAXaD7wkWfjbM2JB#fight=130) uses older actor IDs, so match those by name, actions and HP. The longer runs show more repeats. Compare the [mechanic guide](https://ffxiv.consolegameswiki.com/wiki/Halatali_(Hard)) and [party guide](https://www.ffxivinfo.com/dungeons/halatali-hard) for interactions.

* [Pyracmon](https://www.fflogs.com/reports/fmhNzCPqWXJxK7rk#fight=187) has 66,672 HP. The longer opener starts Swipe at 9.5s, Predatorial Instinct at 14.1s, Swing at 16.1s and Eye of the Beholder at 23.1s. The 16s 1000-tonze cast starts around 26.6s. The 4,000 HP mammet casts Microwall for 6.5s. Gather within six yalms before it finishes. Four Glowers follow roughly 4.5s apart. The [2020 attempts](https://www.fflogs.com/reports/AfRjXvrPCY7ZBWHn#fight=20) show variation in opener length and Glower count.
* [Catoblepas](https://www.fflogs.com/reports/fmhNzCPqWXJxK7rk#fight=190) has 55,560 HP. Bull Charge and Cold Stare precede Jettatura. Use separate Shadowy Orbs during the 8s Demon Eye. A second Jettatura precedes the 6,945 HP Tainted Eye. Destroying it stops Bestial Roar, which otherwise repeats around every 8s. The [2018 sample](https://www.fflogs.com/reports/3jx6Xg4yBFZLbJ9C#fight=16) also records this eye HP.
* [The gladiators](https://www.fflogs.com/reports/fmhNzCPqWXJxK7rk#fight=194) begin together. Franz has 7,778 HP, Langloisiert 6,111, U'linbho and Silent Moss 5,556 each. [Mumuepo and Narasimha](https://www.fflogs.com/reports/AkHVJpgt1N6D3f8R#fight=20) enter after all four fall with 29,169 and 34,030 HP. Standstill casts for 4s and binds two players. Free them at the active scepter before the 12s Thal's Fury finishes. Narasimha attacks independently.

Opener selection, targeting, helper positions, ability potencies and status strengths are estimates. The timings use representative cast starts and the 3.3 client action sheet. A fixed mammet location and cycling scepter locations approximate the guide mechanics. The original shortcut route remains.

#### Brayflox's Longstop (Hard)

Duty 20 keeps the three shortcut checkpoints in territory 362. Ten distinct public FF Logs event sets span October 2016 through April 2021. Seven include boss casts. The 2016 samples lack the boss resource and cast detail needed to establish the exact patch 3.3 values. The recorded HP below comes from later pre-squish runs. The client supplies cast lengths and area shapes.

* The [Illuminati Commander](https://www.fflogs.com/reports/dLhfFvND7Zz9QCpK#fight=268) has 56,976 HP. Snipers have 4,528 HP and fire roughly 3.7 seconds apart. The first Goblin Rush lands around 11 seconds. Hot Cross Bombs use two pairs of perpendicular lines staggered by about 0.6 seconds.
* [Magitek Vangob G-III](https://www.fflogs.com/reports/xLV7jhfMk3zmG9w1#fight=263) has 58,893 HP. Drill Cannons opens at 12 seconds. Needle Burst, Career, Oversurge and Cermet Drill follow. The 2,166 HP gliders arrive about 28 seconds apart. The inaccessible soldier targets party members with barrels. The encounter retains the last six impact positions for explosions at the end of Oversurge.
* [Gobmachine G-VI](https://www.fflogs.com/reports/dLhfFvND7Zz9QCpK#fight=276) has 52,948 HP. The long pull shows three Scrambles and three carpets of 18 bombs each. Status 481 starts about 2.4 seconds after Scramble, Carpet Bomb follows at 21.6 seconds and Burst starts landing around 40 seconds. Hits displace the 5,556 HP small bombs. The last phase adds a stationary 7,195 HP Giant Bomb. The [September 2020 pull](https://www.fflogs.com/reports/4F8DYnQxwNV1fRKv#fight=8) also shows contact damage during Scramble.

The 80/50/20% Scramble thresholds, lap path, contact radius, bomb positions and push distance, barrel behavior and damage potencies are estimates. Corridor packs and the route between arenas are outside this boss pass.

#### Haukke Manor (Hard)

Duty 19 keeps the three shortcut stops in territory 350. Eight public FF Logs event sets from July 2020 through November 2021 cover the pre-squish duty. Seven include cast events. The 3.3 client provides cast lengths and area shapes. The later runs approximate the earlier combat timeline.

* [Manor Jester](https://www.fflogs.com/reports/tZAzxKgTrVy3FP8N#fight=73) has 61,116 HP. Two 688 HP butlers start with him. The later pair uses an estimated 50% trigger. Blizzard starts at 1.2s, Void Blizzard III around 12s and Void Blizzard at 23s.
* [Ash](https://www.fflogs.com/reports/tZAzxKgTrVy3FP8N#fight=75) has 66,672 HP. Prime Guillotine starts around 11s. Four Dismember casts follow at half-second intervals. Death Scythe pulses every 2.6s. The first Abyssal Charge starts around 44s, with seven simultaneous lanes about 4.2s later. The blade paths, safe gap and timing of the 4,305 HP Taurus Minion and 8,611 HP Planar Fissure are estimates.
* [Halicarnassus](https://www.fflogs.com/reports/tZAzxKgTrVy3FP8N#fight=79) has 88,896 HP. The Sentry (8,611) shields her. Two Maidservants (10,332 each) and Lady Amandine (22,388) follow. Adds survive at 1 HP. Blood Sword heals for remaining HP four seconds after Fatal Allure starts. Blood Rain begins two seconds later. [Another pull](https://www.fflogs.com/reports/w8mTaPF6pGcvfJQX#fight=9) shows an intermediate rain. The 80/60/40% wave triggers, 20/60% rain boundaries and damage potencies are estimates.

#### Copperbell Mines (Hard)

Duty 18 uses territory 349 and the existing three shortcut stops. Ten distinct public FF Logs event sets from July 2019 to November 2021 cover the pre-squish duty. Five reports provide sustained cast sequences for all three encounters. The observations below use time from each boss's first combat event. The 3.3 client supplies cast lengths and area shapes.

- [Hecatoncheir Mastermind](https://www.fflogs.com/reports/3FKTk8aLqzcwfGWy#fight=22) has 50,059 HP. Blizzard is the filler. Dark Fire III starts around 6.5 seconds and is scheduled three times. Grand Slam and Smite of Rage follow. Mining Dross groups apply Poison, Paralysis and Disease. Two Rockvaulters and the Flambeau join the fight.
- [Gogmagolem](https://www.fflogs.com/reports/GhbrKzQ8gC3XwZB2#fight=14) has 209,989 HP. Rockslide, Plaincracker and Stone Skull open the fight. Earthen Heart repeats about every 15 seconds below 36% HP. The offline party places Waymaker Bombs automatically. Burst checks distance at detonation and deals 30,000 to the golem and 2,000 to nearby party members. [Biggy](https://www.fflogs.com/reports/VxTqACKdR1mf9wra#fight=21) has 6,194 HP and must die after the golem.
- [Ouranos](https://www.fflogs.com/reports/WHgDbw1Ax69hKmPZ#fight=30) has 107,175 HP. Grand Slam opens around 7.3 seconds. Mercurial Strike opens around 19.5 seconds. Power Attack begins near 70% HP and Impact Roar near 40%. The two Sand Pillar sources alternate about every 600 ms.

The shortcut bypasses the corridors. Separate checks cover active pack profiles and Stone. Dormant layouts, the original bomb transport and worm feeding interactions, and persistent floor hazards are outside this model. Positions, wave timing, status durations and potencies are estimates. Earthbreak's helper uses the other Abyss Worm's HP because the reports supplied no independent maximum.

#### Pharos Sirius (normal)

Duty 17 uses the existing shortcut and four arenas. Max HP and action IDs come from 13 public FF Logs reports from 2019 to 2021. Ten reports with separate, sustained fights supplied the timing sample. Start times below count from the boss's first combat event. The timings are representative of those runs. Add HP gates, positions, potencies and effect tuning are approximations.

- [Symond](https://www.fflogs.com/reports/4LzkvpP29AyYWbcH#fight=12) has 58,032 HP. Piercing Thrust starts at 7.9 s, Corrupting Shot at 13.8 s, Crystalline Shot with a central shower or paired showers around 19.9 s and Giga Slash at 44.5 s. Three hound waves support him. The hounds aim their spit at their primary target.
- [Zu](https://www.fflogs.com/reports/4LzkvpP29AyYWbcH#fight=17) has 53,559 HP. Breath Wing starts at 9 s. Climb starts around 28.2 s, followed by three Sonic Storms spaced 2.4 s apart and Alight. Intact eggs take 15 s to hatch. Each broken egg adds eight Brood Rage stacks. At 16 stacks Zu can use Flying Frenzy, spending four stacks. Rage also decays by one every five seconds. Cockerels tether to a random player and attack from range. Sonic Storm follows the primary target.
- [Tyrant](https://www.fflogs.com/reports/TYa6GfLQXFnAg9pm#fight=54) has 25,502 HP. Aero Blast starts around 11 s. Whipcrack and four sailors follow. Bombination appeared in one of ten pulls, so the timeline schedules it once.
- [Siren](https://www.fflogs.com/reports/TYa6GfLQXFnAg9pm#fight=55) has 76,533 HP. Deathly Verse opens around 18.9 s, Song of Torment around 32 s and Lunatic Voice around 49.6 s. Cadenza and Lunge alternate every 47.4 s in the model. The archives also show repeated Cadenza and Lunge-first pulls. She vanishes before each special, then returns at the center for Cadenza or at the edge for Lunge. Full healing clears Siren Song. Crawling sergeants immobilize their victims until killed. The party prioritizes these adds, heals affected allies and moves to the center during the disappearance.

[MTQcapture's guide](https://www.youtube.com/watch?v=TvRBiFUqG7k) shows the lower stairs around 1:59, Zu at 2:31, the upper valves at 4:13 and Siren's two reappearances after 5:13. The stair layouts now include double detonations, slimes, a single Predatory Swoop and two clouds. Each valve removes its own cloud. A completed Divide spawns a 3,444 HP fragment, with up to three active per pudding.

The party simulation uses the existing shortcut. Separate tests exercise the traps, both valves and Divide. The full climb has not been tested end to end. The shower impacts do not leave growing pools. Siren's fixed alternation and instantaneous movement between charge endpoints simplify the recorded behavior. The upper cloud position, trap delays and Brood Rage damage bonus are estimates.

#### Amdapor Keep (normal)

We timed 33 boss fights in 11 distinct public FF Logs runs from August 2019 through July 2021. Duplicates and boss pulls shorter than 15 seconds were excluded from timing estimates. Two shorter boss pulls also show the priest starting [Void Fire II](https://www.fflogs.com/reports/2LQ6bHDXMJygjfPp#fight=8) in the preceding phase. Some reports include earlier corridor packs. Times below start at the first event involving the boss and refer to cast starts for actions with a cast bar.

| Fight | Max HP | Observations and implementation |
|---|---:|---|
| [Psycheflayer](https://www.fflogs.com/reports/GhbrKzQ8gC3XwZB2#fight=37) | 55,004 | The 26,668 HP priest casts Thunder and Void Fire, then Void Call near half HP. Psycheflayer starts with Water, Void Thunder III near 10s, Mind Melt near 17s and Canker near 27s. Reanimate awakens a 1,389,000 HP Megalith Marionette and a 5,167 HP Stone Marionette. [Plaincracker and Rockslide](https://www.fflogs.com/reports/A7yK1LpFbPgrf9zt#fight=4) can overlap the boss rotation. |
| [Demon Wall](https://www.fflogs.com/reports/TRdMZGQxLt9acYjq#fight=6) | 52,004 | Murder Hole about every 3.1s. Center Liquefy around 6s, both side lanes around 10s, then a second pair around 20s and 24s. Repel starts around 31s. The next center lane follows about 12s later. The three 2,778 HP helpers are untargetable. The archived runs show no hornets. |
| [Anantaboga](https://www.fflogs.com/reports/czXPCDL3y8hxVBrW#fight=94) | 81,395 | Rear Tail Drive, frontal The Look and Rotten Breath, then a seven-second Imminent Catastrophe cast near 40s. A 4,132 HP Dark Helot can cast Terror Eye after the blast. |

The corridor profiles cover twelve existing enemy types. The three staff-wielding Lunatic Followers have 3,013 HP. [The other recorded enemies](https://www.fflogs.com/reports/GhbrKzQ8gC3XwZB2#fight=37), including Soul Collectors, have 8,611 HP. The linked casters open with Void Call, then Thunder after about 9.7s and roughly every 3.4s. The linked caster script also schedules Void Thunder III if the caster survives.

The reports establish the observed skill set and HP for these actors. They do not establish exact patch 3.3 behavior. The implementation estimates damage, status durations, activation thresholds, wall travel and repeats beyond the recorded kills. The short route still uses the existing checkpoints. The early priest kill path reveals Psycheflayer even if the party interrupts the summon.

#### The Wanderer's Palace (normal)

The four-player route uses the shortcut and three boss arenas. Eleven distinct public FF Logs runs from 2020 and 2021 supplied 33 fights before the Endwalker stat changes. We excluded a duplicate and a very short run. Times below are relative to the pull and refer to cast starts for actions with a cast bar.

| Fight | Max HP | Observed sequence |
|---|---:|---|
| [Keeper of Halidom](https://www.fflogs.com/reports/2GPZrzpnt3FdHQgk#fight=51) | 55,004 | Beatdown near 7.3s, Inhale at 11.4s, Goobbue's Grief at 14.5s, Moldy Sneeze at 23.8s and Moldy Phlegm near 31.1s. Grief poisons nearby players. Both mold attacks can reduce healing received. |
| [Giant Bavarois](https://www.fflogs.com/reports/4LzkvpP29AyYWbcH#fight=53) | 48,892 | Fire starts at 8.8s and repeats every 11.2s. White, green and purple adds have 1,833 HP each. Surviving adds start Blizzard, Aero or Thunder around 22s. Amorphic Flail appeared once late in the fight. |
| [Tonberry King](https://www.fflogs.com/reports/4LzkvpP29AyYWbcH#fight=55) | 65,644 | Lateral Slash near 5.8s and 13.9s. Whetstone at 18.9s and 38.9s precedes Sharpened Knife by about 7.1s. Everyone's Grudge starts near 29.9s and repeats after about 30s. |

Tonberries have 611 HP. At 1 HP they cast Rancor Release on the King before dying. Everyone's Grudge consumes the accumulated stacks on cast completion. Compare a [hit without Rancor](https://www.fflogs.com/reports/b948BQYP2RLtTjk7#fight=41) with the [one-stack hit](https://www.fflogs.com/reports/2GPZrzpnt3FdHQgk#fight=56) and [two releases together](https://www.fflogs.com/reports/XzxfcdwtbLVRg9P8#fight=43). The first stack raises potency to five times the base. Additional stacks use the same estimated increment.

These reports cover later versions of the original encounters. The exact patch 3.3 schedule, longer repeats, wave thresholds, extra Tonberry positions, potency and some status durations are estimates. The route still skips the intervening packs.

#### Castrum Meridianum and the Praetorium before patch 6.1

The level 50 routes use eight party members. For each territory we compared 19 public reports from before the Endwalker stat changes. Seventeen Castrum reports and thirteen Praetorium reports contain casts. The others supply damage or HP observations only. These are later runs of the original duties. They do not establish exact patch 3.3 timings.

| Castrum encounter | HP | Observed attacks and implementation |
|---|---:|---|
| [The Black Eft](https://www.fflogs.com/reports/tZAzxKgTrVy3FP8N#fight=59) | 65,699 | Photon Stream at about four-second intervals, first Magitek Cannon cast at 11.8s. The Eft stays in its room. The war hound and Laquearius join at 55% HP, then the Signifer joins at 25%. First recorded contact clusters near 49%, 48% and 16% respectively. The earlier spawn thresholds allow time to approach. |
| [Canister carriers and escort](https://www.fflogs.com/reports/MVTRGk93nXfQmz2Z#fight=71) | 12,917 / 10,332 | Two Magitek Vanguards use Drill Cannons and Cermet Drill. The eastern Magitek Reaper uses Photon Stream and Magitek Cannon. Each supply group drops its incendiary at the defeated Vanguard. |
| [Magitek Vanguard F-1](https://www.fflogs.com/reports/MVTRGk93nXfQmz2Z#fight=73) | 87,590 | Cermet Drill, Drill Cannons and late Overcharge with two waves. |
| [Magitek Colossus Rubricatus](https://www.fflogs.com/reports/tZAzxKgTrVy3FP8N#fight=65) | 87,590 | Magitek Field grants Vulnerability Down. Grand Sword and Exhaust lead into Magitek Ray and Grand Strike. |
| [Magitek Colossus](https://www.fflogs.com/reports/tZAzxKgTrVy3FP8N#fight=68) | 25,835 | One guard after the anti-aircraft battery represents the final defense. Grand Sword, Magitek Ray and Exhaust start around 5.6, 9.3 and 14.9 seconds. These are medians relative to the first recorded Colossus cast in each fight, so pulls with several Colossi can skew them. |
| [Livia in armor](https://www.fflogs.com/reports/MVTRGk93nXfQmz2Z#fight=80) | 23,890 | Four [artillery cannons](https://www.youtube.com/watch?v=mhgqmPwNh2U&t=396s) deal 3,000 per shot. Two missile racks serve separate loaders. Select a rack, protect its loader and operate the loaded cannon within seven yalms. Damage comes from the operator. Holding a cannon targeted cannot fire a second shot. Loader travel takes three seconds each way, and wrecked equipment recovers after 15 seconds. A wrecked loader detonates within six yalms for 99 damage to nearby players and 132 to nearby cannons, using archived median damage. Ordinary hits and periodic effects deal 1% damage. Waves of four enter at 75% and 50% HP. First contact in 18 reports was at a median of 74% and 48.5%. |
| [Livia on foot](https://www.fflogs.com/reports/BqcFk8fnxwhmPtWd#fight=49) | 131,399 | Order to Attack redirects the surviving soldiers from two groups of four. It puts the marked player just ahead on enmity so the tanks can recover. The Colossus ignores the order. Delta Trance and Angry Salamander give way to Aglaia Bite below 11%. A few runs show the start of Aglaia Climb just before defeat. |

The [opening pull](https://www.fflogs.com/reports/tZAzxKgTrVy3FP8N#fight=58) includes an 8th Cohort Centurion. Layout 4248336 is the perimeter placement selected for it. Eleven level 50 profiles cover 46 patrol placements outside the encounters. This includes both Eques name IDs, ranged Sagittarius, Signifer and Medicus, and the Reaper, Colossus and Death Claw. An ordinary Medicus can cast Cure on an injured ally sharing its threat list. In the archived reports 171 of 180 casts targeted another actor. The patrol Death Claw (2250) uses Defensive Maneuvers, Shred and The Hand. There are no outgoing casts from the smaller Rubricatus variant (2256) in these reports.

The [original guide](https://www.youtube.com/watch?v=mhgqmPwNh2U&t=131s) shows the disposal chute after the Eft and the two pumps after the third searchlight. Take the chute, switch off the searchlight and collect the western and eastern incendiaries. Each pump consumes one charge. The chute stays usable for followers. Clearing a sector opens its barriers and advances the optional shortcut at major checkpoints. No group relocation occurs.

After the first key Cid travels the seven server paths from 4249165 through 4312439. He breaches the cermet wall near the [8th Cohort Secutor](https://www.fflogs.com/reports/tZAzxKgTrVy3FP8N#fight=63). The Secutor uses Featherfoot and Triple Threat. Switch off the next searchlight to send Cid toward Rubricatus. He alternates Photon Stream and Magitek Cannon on the 25,196 HP field generator after the pull. His attacks continue if the group defeats Rubricatus before he arrives. Collect the second key and use both Magitek terminals to open the southern gate.

The [assault craft sequence](https://www.youtube.com/watch?v=mhgqmPwNh2U&t=302s) follows the last two searchlights. The craft starts a cast about every 3.2 seconds using [Mana Cannon](https://www.fflogs.com/reports/tZAzxKgTrVy3FP8N#fight=67). All three cannons share a six-hit counter with a hull warning on hit three. This estimate follows the message order at 5:14. Each shot uses a two-second action. The third generator falls when the craft lands. Director byte 1 reveals rows, byte 2 tracks the single searchlights and bytes 4 through 9 hold the six counters.

Travel speed, aircraft height and descent, escort volleys, reload and repair durations, target priorities and damage tuning are estimates. The eight mini cannons have no outgoing attacks in these reports. The previous assisted client run confirmed all eight HUD rows. The new continuous route and manual artillery require a fresh client run.

In territory 217, Magitek Reapers (bases 2248 and 2254) use the soldier appearance with mount 14. Armored Livia (base 2027) uses mount 16. The client showed the dark Reaper and white armor, respectively. Livia's second phase remains on foot.

| Praetorium encounter | HP | Observed attacks and implementation |
|---|---:|---|
| [Mark II Magitek Colossus](https://www.fflogs.com/reports/zfgdtCQG7rJ4NARm#fight=10) | 69,450 | Grand Sword, Magitek Ray and Exhaust start around 6.4, 9 and 14.5 seconds. |
| [Nero](https://www.fflogs.com/reports/zfgdtCQG7rJ4NARm#fight=14) | 125,010 | Sideswing, Wheel of Suffering, Iron Uprising, augmented attacks and a Magitek Death Claw. |
| [Gaius](https://www.fflogs.com/reports/zfgdtCQG7rJ4NARm#fight=15) | 157,679 | Innocence and Heirsbane give way to five Hand of the Empire casts about 2.35s apart. |
| [Ultima Weapon](https://www.fflogs.com/reports/zfgdtCQG7rJ4NARm#fight=16) | 262,798 | Two opening ray sequences under Vulnerability Down. The first auto-attack was at a median of 36.8s in 13 reports (34.3?39.1s). At 37s the 99% damage reduction ends and auto-attacks unlock. Ceruleum Vent, Vulcan Burst, primal attacks and late Homing Lasers follow. |
| [Ultima Weapon, second arena](https://www.fflogs.com/reports/6AMknqTYphWZcyL2#fight=58) | 175,208 | [The burning arena](https://www.youtube.com/watch?v=KN1kL_B7qms&t=2170s) uses layout 4305719. Homing Lasers follow Ceruleum Vent. Magitek Bits (1,111 HP) enter in groups of two and four at 86% and 70% HP. They aim Assault Cannon independently every 5.9s. The helpers cast rays and Freefire. Tank Purge starts around 84s. Ultima begins near 6% and has a 30s cast bar. |
| [Lahabrea](https://www.fflogs.com/reports/6AMknqTYphWZcyL2#fight=59) | 87,673 | Layout 4305720 in the same room. Dark Orb, Grip of Night and Shadow Flare. [Blessing of Light](https://www.fflogs.com/reports/zfgdtCQG7rJ4NARm#fight=18) at 3s is a visual cue. Sea of Pitch targets up to three distinct living party members at about 28s in separate four-yalm circles. |

The old helper layouts 4323731 and 4331588 no longer award boss XP. Support actors disappear on victory. Damage scaling, protection duration, wave thresholds, movement, repeated cycles beyond recorded kills and overlapping helper patterns are estimates. An actor ID can represent many simultaneous casts in the archive. The number of Bits, the five extra Bit locations, the enmity lead and the three-target cap on Sea of Pitch are approximations. The recorded Blessing cast alone does not establish a stat bonus. The logs show Ultima starting but do not establish its completed damage.

### Company of Heroes through Garuda

#### Normal trial HP

FF Logs event resources expose `maxHitPoints` separately for each actor instance. The sampled pulls are from 2017-2021 in territories 206 and 208. They establish historical values for these duties, with no exact patch 3.3 pull in this sample. Normal mode uses the observed maximum HP for both bosses and their supporting actors.

| Actor | Max HP | Observations |
| --- | ---: | --- |
| Titan | 26,070 | 4 pulls |
| Titan's Heart | 5,332 | 4 pulls |
| Granite Gaol | 592 | 8 gaols |
| Garuda | 47,300 | 4 pulls |
| Razor Plume | 215 | 42 plumes across 3 pulls |
| Monolith | 8,210 | 14 pillars across 4 pulls |

The HP comparison excludes spell emitters. Both inner and outer Razor Plumes use the same HP.

The Navel samples cover [2017](https://www.fflogs.com/reports/wCKBPMZ8DyaWRAYk#fight=97), [October 2019](https://www.fflogs.com/reports/v24wmbG6KfNBpWRq#fight=487), [December 2019](https://www.fflogs.com/reports/fmhNzCPqWXJxK7rk#fight=264) and [2021](https://www.fflogs.com/reports/WHgDbw1Ax69hKmPZ#fight=22). The Howling Eye samples cover [2017](https://www.fflogs.com/reports/BAmawqNf6GRKbpjX#fight=12), [2019](https://www.fflogs.com/reports/BdYr9NjV81QMK7zT#fight=53), [July 2020](https://www.fflogs.com/reports/GYhcRzdVB6a3K1w9#fight=198) and [September 2020](https://www.fflogs.com/reports/W3AbBwrZLDaVQH9n#fight=56).

#### Encounter mechanics

Lord of Crags opens the Navel at sequence 2. Compare the [first jump](https://www.youtube.com/watch?v=j0P3W9h02zE&t=109s) and [second landing and heart](https://www.youtube.com/watch?v=3_ihK8OyzjU&t=165s). At 80% and 50% HP, Titan lifts off where he stands. He moves to the center while hidden. The warning ring appears about three seconds after takeoff, then Geocrush lands after a three-second cast. Titan pauses for about 1.7 seconds before moving again. The remaining platform radii are 23 and 20 yalms, based on the s1fa phase 3 and 4 collision meshes. Move away from the center for Geocrush but stay inside the warning ring. The heart has a 60-second deadline. Granite Gaol applies Fetters (292), interrupts casting and holds the prisoner in place. Break the gaol before Granite Sepulchre finishes its 15-second cast. The current penalty is 75% of the prisoner's maximum HP.

Both trials open with *Weight of a Whisper* (157). Listen for the change to *Weight of His Will* (158) during the first Geocrush warning. [Normal](https://www.youtube.com/watch?v=3_ihK8OyzjU&t=165s) goes straight to *Heartless* (160) on the second warning. [Hard](https://www.youtube.com/watch?v=2oF7b_YSKvg) adds *Weight of the World* (159) on the second warning and reaches *Heartless* on the third. The heart theme continues through Titan's return jump. *Under the Weight* (156) starts as he becomes targetable for Earthen Fury. Rejoining uses the current phase music. A wipe restores the opening track.

Both trials keep the same actor and party claim during Titan's jump. On the 3.3 DX11 client, timeline 1440 plays a short hop and timeline 140 can return to idle while the warning is still active. Timeline 4609 plays the full takeoff and holds Titan offscreen. The server moves him to center after lift-off. Timeline 4610 releases the airborne pose just before Geocrush (1437) takes over. After the heart breaks, 4610 supplies the landing on its own. Check that Titan leaves the platform once, stays out of sight until the landing animation, and returns with a red name.

Both trials use two bitmasks from the 3.3 Navel director. Byte 0 hides floor groups in the order of s1fa phases 1 through 5, followed by a combined copy of the first two. Start at `0x20` to hide the copy. Geocrush changes this to `0x23` and then `0x27`. Byte 1 lights the warning rings (`0x03` and `0x04`) and clears on landing. The two outer groups share the first ring. Both masks change in one director packet. A wipe restores the intact floor, and victory leaves the surviving floor in place.

The [Hard trial](https://www.thonky.com/final-fantasy-xiv/duties/the-navel-hard) uses three Geocrush jumps. The [estimated HP thresholds](https://www.allgamestaff.it/final-fantasy-xiv-a-realm-reborn/primals-the-navel-hard/) are 90%, 75% and 55%. The last jump warns with `0x08` and leaves a 16-yalm platform with floor mask `0x2F`. The heart attaches to Titan's chest using BNpcBase 1508 on Hard and 1507 on Normal. Breaking it triggers a separate jump before Earthen Fury without removing another ring.

Only the heart is targetable during the shield phase. After the heart breaks, Titan pauses for about 1.7 seconds, jumps and lands in the center about five seconds after the break. He braces for another 2.5 seconds before Earthen Fury. The floor stays the same size. On Normal, the [archived January 2017 fight](https://www.fflogs.com/reports/wCKBPMZ8DyaWRAYk#fight=97) shows Landslide about 11.3 seconds after Earthen Fury, Rock Buster at 19.7, Weight of the Land at 21.7, two stomps at 29.9 and 31.1 and Rock Throw at 36.7. These offsets repeat every 30.1 seconds. Titan casts 644 while up to two helpers place 973 at distinct party members' positions. The server protects that cast from stuns so it stays in sync with both warnings. Compare the [jump and final rotation](https://www.youtube.com/watch?v=3_ihK8OyzjU&t=205s) and the [normal trial guide](https://ffxiv.consolegameswiki.com/wiki/The_Navel). The intervals, HP and potencies are estimates.

[Landslide](https://www.youtube.com/watch?v=3_ihK8OyzjU&t=224s) locks its direction toward the chosen player when the cast starts. The warning, effect and rectangular hit area all start at Titan's feet. Landslide resists stun throughout the cast, including stuns that were already in flight. Action 650 uses Knockback row 3 for a 20-yalm push. The server sends the companion movement to the party leader and pauses navigation for the slide (estimated at 0.8 seconds). The client reports the player's position after collision. A grounded player survives contact with the rim. A drop of more than three yalms below the deck counts as a fall and prevents raising during the pull. That cutoff is an estimate. Companions use the reduced floor radius for support and simulate the descent because their navigation mesh still covers the outer rings.

The heart and Graffias's tail use separate targetable actors based on the 3.3 BNpcParts rows. The client floor animation, attached model parts, knockback and fall presentation still need in-game verification. The party simulations use a Lancer with a Gladiator, Archer and Conjurer. They skip corridor travel. The simulated Lancer switches to the heart and gaols and sidesteps Landslide. Both trials have a separate test that checks the client spawn slot during takeoff and landing, then hits two companions with Landslide. With party movement running, one lands at 23 yalms and the other falls at 25.2 yalms on the first reduced platform. Companion movement and skill selection run through the normal party AI.

In [Qarn](https://www.youtube.com/watch?v=q4GS1N9pMcI), step on the lit panel for Doom and interrupt Final Sting. Check the [Guardian and Adjudicator fights](https://www.youtube.com/watch?v=DKbGEtRC99k) for Soulstone respawns, heads on panels and Verge attacks. The route tests cover both choices at the scales.

Qarn Normal uses 11 public FF Logs reports from September 2019 through November 2021. Three very fast clears contribute HP evidence only. No patch 3.3 run turned up in the earlier search. The 3.3 client sheets confirm the action variants, areas and cast lengths. The HP values below come from the historical reports. Phase thresholds, repeated timers, damage and debuff durations are estimates.

| Encounter | Max HP | Checks |
| --- | ---: | --- |
| [Teratotaur](https://www.fflogs.com/reports/z9CKvfJVQR7BrLAH#fight=756) | 23,879 | Triclip and Mow open the fight. At about 75%, look for Frightful Roar and two 510 HP Dung Wespes. Reinforcements follow about 45 seconds later. [Mortal Ray](https://www.fflogs.com/reports/2cayM7rFjv941h3V#fight=1018) repeats about every 19.5 seconds in the middle phase. The regular attacks resume at 25%. |
| [Temple Guardian](https://www.fflogs.com/reports/z9CKvfJVQR7BrLAH#fight=760) | 13,089 | The 7,061 HP Soulstone protects the body. Check Boulder Clap at 7.5 seconds. After each break and 20-second stagger, expect True Grit, Rockslide, Stone Skull, Obliterate and Boulder Clap. Check that stunned companions recover. |
| [Adjudicator](https://www.fflogs.com/reports/z9CKvfJVQR7BrLAH#fight=765) | 28,885 | Seal the 574 HP Sun Juror. Check Darkness, Paralyze and Creeping Darkness. The 446 HP Mythril Verges cast Verge Line about every six seconds or channel Verge Pulse for ten seconds. The number of single summons varies by run. The model uses two line summons and a pulse before the four corners activate near 30%. |

The [Temple profiles](../data/encounterTimelines/dungeons/theSunkenTempleofQarn/Temple.json) use 2,732 HP for roaming packs and the four existing Qarn Facer placements. Facers cast Darkness. The heads on the five seal plates have 819 HP and also use Darkness. Check the Temple Bees' Final Sting after about 30 seconds, compared with about 14 seconds for the boss's Wespes.

In [Cutter's Cry](https://www.icy-veins.com/ffxiv/cutters-cry-dungeon-guide), each sand passage remains usable after the first traveler. Move out for Ram's Voice and into the center for Dragon's Voice.

The [October 2016 run](https://www.fflogs.com/reports/Fbk86CpQJnVf4Tdh#fight=19) and [August 2017 run](https://www.fflogs.com/reports/b74qhYd6H1CxXyRJ#fight=6) agree on 21,700 HP for the Princess, 32,550 for the Giant Tunnel Worm and 49,600 for Chimera. Most ordinary enemies had 5,037 HP and Sentries had 2,518. The Princess opens with Mandible Bite, Silence and Trap Jaws at about 6, 16 and 25 seconds. Silence lasts five seconds. Haste and the 2,480 HP Marshal arrive around one third health. Interrupt Formic Pheromones or kill the Marshal during its cast to prevent reinforcements. The [2017 fight](https://www.fflogs.com/reports/b74qhYd6H1CxXyRJ#fight=6) shows three 232 HP Soldiers. The extra Guard's HP remains an estimate.

The [worm](https://www.fflogs.com/reports/b74qhYd6H1CxXyRJ#fight=11) opens with Sandstorm every eight seconds, uses Sand Cyclone around 24 seconds and lands Earthbreak near 39 seconds, then roughly every 43 seconds. [Chimera](https://www.fflogs.com/reports/Fbk86CpQJnVf4Tdh#fight=28) starts with breaths around 6 and 15 seconds. The first voice is scheduled at 23 seconds and the next about every 20 seconds. Either voice can [repeat](https://www.fflogs.com/reports/b74qhYd6H1CxXyRJ#fight=16). Watch the [eye messages](https://www.youtube.com/watch?v=uXcb2GmzRso&t=218s). Blue gives three seconds to run out and violet gives 4.5 seconds to move in. From about 61% HP, Cacophony pursues one player every 30.5 seconds. Keep moving away from the orb until Chaotic Chorus hits at 12 seconds. Ram's Keeper joins near 31%. Ram's Breath can inflict [30 seconds of Heavy](https://www.fflogs.com/reports/3hNbtM8YQczaR4k1#fight=111). [Chaotic Chorus](https://www.fflogs.com/reports/MnTt32KC6bRxAhXB#fight=83) can paralyze for 30 seconds. Cast choices, thresholds, speed and damage remain estimates.

In the Eyes of Gods and Men, The Heretic among Us and History Repeating use simplified solo waves. Failure keeps the entry sequence. In Pursuit of the Past opens the Stone Vigil at sequence 3. The [cannons](https://www.justpushstart.com/blog/2013/09/09/final-fantasy-xiv-guide-stone-vigil-overview/2/) each target one window. Lady of the Vortex opens the Howling Eye at sequence 2. The return scenes run in Gridania (132) and Ul'dah (130), respectively.

The [Guardian pull](https://www.youtube.com/watch?v=q4GS1N9pMcI&t=265s) shows the body and Soulstone together. The [break and recovery](https://www.youtube.com/watch?v=aCcyJnOBxCE&t=446s) suggest a 20-second opening. The stone returns on recovery if the Guardian survives. Check the chest model while turning and after a second break.

Fort of Fear and Shadows Uncast provide independent paths to [Dzemael](https://ffxiv.consolegameswiki.com/wiki/Dzemael_Darkhold). The client layout lacks stationary boss spawns, so the encounter uses local layouts for bosses and helpers (70001301ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“70001308 and 70001310ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“70001317) and the 3.3 model rows. Bring the Eye into the active light and break Batraal's crystals.

Stand in a [blue circle](https://www.youtube.com/watch?v=9XGi77azcCU&t=47s) until it disappears. Leaving it empty resets the countdown. The offline timer is fixed at four seconds. As in the [pre-rework route](https://www.icy-veins.com/ffxiv/dzemael-darkhold-dungeon-guide), I opens the optional cell, III and IV open the Grand Hall and VIII and IX disable the final field. Complete each pair in either order. The blue circles and light effects have no floating labels. The [patrol and ordinary enemies](https://www.youtube.com/watch?v=N7_SdZiZfY8&t=103s) keep their names. Defeated corridor enemies stay dead through a retreat or wipe, and door progress is independent of pack clears.

In the normal Howling Eye (20003), Garuda uses the 3.3 departure and return timelines 1415 and 1416. The [first return](https://www.youtube.com/watch?v=9ymKk7cRciQ&t=63s) comes from the north and the [second return](https://www.youtube.com/watch?v=Jz1o5zXvXPc&t=151s) comes from the south. The opener uses Friction, Downburst and Wicked Wheel, with Slipstream delayed until at least 32.2 seconds. [Archived Normal casts](https://www.fflogs.com/reports/BdYr9NjV81QMK7zT#fight=53) distinguish the pre-Blast radial Mistral Song (667) from the later cone (660). Both early returns use 667 as an approximation. The first two waves send six and eight Razor Plumes from Garuda toward the pillars. An eight-plume wave comes from the rim when she returns to the center. Surviving plumes use Featherlance. The HP gates of 80%, 60%, 50% and 43%, wave timings and the three-second [Slipstream stun](https://ffxiv.consolegameswiki.com/wiki/The_Howling_Eye) duration are estimates.

Layouts 4246138ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“4246141 are passive monoliths with three sections each. The 3.3 client renders model m0092b0001 using BNpcState rows 26ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“29 for a full stack, two sections, one section and empty ground. Create uses State[2] and ActorControl 0x1F changes it in combat. Timelines 1713ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“1715 play the corresponding debris and sound. The last break also removes collision and cover.

A pillar loses a section when it falls to 5,473 HP, 2,736 HP and zero. These thresholds divide the observed HP into thirds. The server uses typical logged damage of 991 for Friction, 752 for Downburst, 743 for Wicked Wheel and 755 for Slipstream and early Mistral Song. Featherlance uses an estimated 745 damage. A pillar still grants cover against the Song that breaks it. The tank holds Garuda away from the stones while the damage dealers intercept the plumes. [Early plumes](https://www.youtube.com/watch?v=525wk9tUx3E&t=86s) gather briefly at Garuda before separating. Bind stops flight without delaying detonation. Outer plumes approach from the rim.

[Aerial Blast](https://www.youtube.com/watch?v=525wk9tUx3E&t=207s) counts all surviving sections, then destroys the pillars. The server prevents stuns from restarting the four-second cast and the scripted Song and Shriek returns. The party takes damage even behind cover. [Tank mitigation](https://www.thecomfywizard.com/posts/encounter-garuda) still applies. The two-yalm cover radius, departure stagger and Blast potency curve (1,000 with all twelve sections to 3,880 with none) are estimates for this server's level-44 combat model.

After Blast, layout 4246419 starts Eye of the Storm at the arena center about 16 seconds after impact, then repeats the cast every 5.2 seconds. The next Song starts about 39.5 seconds after impact if Garuda is free. Stay inside the twelve-yalm eye, step behind her for [Mistral Song](https://www.youtube.com/watch?v=Jz1o5zXvXPc&t=308s) and move to the far side of the eye for the next edge Shriek. The late cycle repeats until defeat or reset.

Stone Vigil Normal uses pre-rework [July 2019](https://www.fflogs.com/reports/1mWYFMH39ZJB72ad#fight=2), [October 2019](https://www.fflogs.com/reports/gzVYBANk6xbLhJXr#fight=77) and [November 2021](https://www.fflogs.com/reports/4VZbgMnQaJwjDxpY#fight=49) reports as estimates for 3.3. Chudo-Yudo has 33,433 HP. Two Rakes precede Lion's Breath around 12 seconds. The first Swinge follows the wall run near 24 seconds. Below half health the boss casts twice, about five seconds apart.

Normal Stone Vigil uses director byte 0 for completed objectives and byte 1 for visible rows. The paired values are (0, 1) at entry, (1, 3) after Chudo-Yudo, (3, 7) after Koshchei and (7, 7) after Isgebind. The Strongroom gate changes the checkpoint only. The three Ice Sprite traps run a two-second [wind and snow effect](https://www.youtube.com/watch?v=6f4bNWqqks8&t=533s). Keep each Blizzard group hidden with mask 7 until its ambush. Revealing it starts the gust on the 3.3 client. A visible group can play out before the party reaches the trap. Bertha uses 3.3 EventAction 24 for a two-second channel. Moving away or cancelling leaves Snowfall alone. An isolated 3.3 run confirmed wind at each Ice Sprite trigger, the interrupted bar on movement, successful use of all three cannons and Duty Complete after Isgebind landed. Both dungeon checks used GM travel and scripted damage to advance fights.

[Koshchei](https://www.fflogs.com/reports/RyBwh4Hj76xfManQ#fight=27) has 34,903 HP. Spiked Tail applies Poison around 19 seconds. Typhoon starts near 60% HP and Blazing Trail (1030) near 40%, each repeating roughly every 20 seconds. Interrupt Snowfall with the cannon facing the occupied window. An uninterrupted dragon can recast about every 4.2 seconds. Hallway wyverns use the separate Blazing Trail (1021) with a one-second warning here. Pack HP is 3,820 except for the first ambush of three Ice Sprites at 5,577 each.

[Isgebind](https://www.fflogs.com/reports/gzVYBANk6xbLhJXr#fight=79) has 51,436 HP. The pull spans fights 79 through 81 in that report. Isgebind takes off near 85% and 40% HP. Dodge one Cauterize on the first flight. On the [second flight](https://www.fflogs.com/reports/gzVYBANk6xbLhJXr#fight=81), move out of two rounds of Sheet of Ice before dodging two perpendicular passes. Each lane is 20 yalms wide and 48 long. The dragon lands on the highest enmity target. Rime Wreath follows the first Touchdown by about ten seconds, Frost Breath follows the second by about four. The server uses the 3.3 takeoff (565), Cauterize (1026) and Touchdown (1027) animations. The thresholds, lane offsets, ice patch lifetime, damage and status durations are estimates.

The [terminal III countdown](https://www.youtube.com/watch?v=DyEdHt0dN14&t=652s) takes about ten seconds. An occupied terminal keeps its blue circle and starts pulse state 18. State 28 stops the pulse. Stepping off resets the timer. The four Darkhold milestones are the Grand Hall gate, Taulurd, the level IV field and Batraal. The All-seeing Eye and the transporters do not complete additional HUD rows. Director byte 2 reveals subsequent rows and byte 3 records completions. A 3.3 client check confirmed the ring during occupancy and the Grand Hall check after terminals III and IV. Direct field checks confirmed the next two rows. After all three crystal breaks and Batraal's defeat, the 3.3 client removed the list, showed Duty Complete and opened the exit. A separate final checkmark was not visible.

Dzemael Darkhold uses the [July 2017 Eye](https://www.fflogs.com/reports/NL6H32fX9wGmptgR#fight=15), [Taulurd](https://www.fflogs.com/reports/NL6H32fX9wGmptgR#fight=19) and [Batraal](https://www.fflogs.com/reports/NL6H32fX9wGmptgR#fight=23) as the closest available samples. The [November 2019 run](https://www.fflogs.com/reports/prbTvZQDHNnRqymd#fight=29) confirms the same boss HP (40,850, 38,700 and 53,750) and 4,300 per crystal. Ordinary enemies use 6,815 HP from the earlier run. The later samples show 4,751. These are proxies for patch 3.3.

Eight additional archive checks confirmed the three boss HP pools. In the [Eye pull](https://www.fflogs.com/reports/Zdz4GfTqPrFhyH3w#fight=19) and other runs, Cursed Gaze and Dread Gaze start in different orders relative to Eyes on Me. The fixed opener uses 7.4s, 18.4s and 21.6s respectively. [Taulurd](https://www.fflogs.com/reports/bA2Y8MgdZxTLR9zB#fight=193) opens the smash and elbow rotation around 5.5s and starts Straight Punch around 27s. [Batraal](https://www.fflogs.com/reports/bA2Y8MgdZxTLR9zB#fight=197) can use Grim Cleaver as his first skill. The [original guide](https://www.youtube.com/watch?v=9XGi77azcCU&t=204s) shows his crystal tether and later ground effects.

The Eye alternates Cursed Gaze and Dread Gaze, pulses Eyes on Me and summons pairs of Mouches Volantes and Amanuenses (1,290 HP each). Four Deepvoid Slaves use Firewater and Boulderdash from the ledge. Taulurd gains Hot Hands around 30%. Batraal tethers to a crystal below 90%, 65% and 40%, aiming Desolation (958) about every 5.3 seconds while shielded. After the last break, Hellssend precedes a slower Desolation cycle and Sea of Pitch. Wave thresholds, helper positions, damage, effect durations and the single repeating Void Pitch target are approximations. The 13 passage crystals use the 15-second recast from the local action sheet even though some recorded intervals are shorter.

In Dzemael Darkhold the [corridor Eye](https://www.youtube.com/watch?v=DyEdHt0dN14&t=159s) uses layout 4000401 and walks server path 4235920 in both directions. It can take damage while crossing a light, but it keeps moving and survives until the gate opens. The [pre-rework mechanics](https://ffxiv.consolegameswiki.com/wiki/Dzemael_Darkhold) give players in the light Crystal Veil (322), reducing ordinary incoming damage by 80%. Eyes on Me hits for 101 there and 1,001 outside. The seven nine-yalm zones use the centres of r1r1 gimmicks 4297121ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“4297127.

Bring the boss into the lit area to remove Invincibility (325). The [dimming warning](https://www.youtube.com/watch?v=DyEdHt0dN14&t=805s) gives about 12 seconds to get ready to move. The first light switches about 68 seconds after the pull, then every 62 seconds. The patrol has 645,000 HP and pulses every ten seconds. Light timings, order and the patrol starting point are estimates. The boss starts at the end of path 4247131. All four lights return [after the kill](https://www.youtube.com/watch?v=DyEdHt0dN14&t=1003s). Check the glow and warning in the client when crossing to another light.

The Aurum Vale uses 12 public reports from 2019 through 2021. No patch 3.3 run was available. [Locksmith](https://www.fflogs.com/reports/NvBLkzaxhnmAdDrZ#fight=2) has 53,394 HP. Gold Rush applies Gold Lung about every 21 seconds. Gold Dust starts around 26 seconds and changes to pairs around 60% HP. The delayed rule comes first so both timers start on the same update. [Coincounter](https://www.fflogs.com/reports/NvBLkzaxhnmAdDrZ#fight=6) has 55,538 HP. Animal Instinct precedes Eye of the Beholder by about three seconds near 70% and 35%.

[Miser's Mistress](https://www.fflogs.com/reports/8aMZBN2yKHk4JxPF#fight=17) has 67,513 HP. Sow produces five attackable fruits with 492 HP each. After a 15-second Germinate, survivors hatch into 808 HP seedlings. Normal route seedlings have 1,618 HP and use attack 872. The smaller hatchlings retain the dedicated Burrs attack 1041. Most other route enemies have 5,396 HP and Goldvines have 8,094 HP. In [the two corridor packs](https://www.fflogs.com/reports/7p6qtP2AvL3JbVr9#fight=10), four and fifteen 369 HP fruit germinate near players. These hatch into ordinary route seedlings.

Use the separate Morbol Fruit objects to clear Gold Lung or Burrs. Companions seek fruit at two stacks. The fruit positions, 35-second replenishment, damage scaling and debuff durations are estimates. The party test skips corridors and checks the three pulls, cast windows, cleansing, wave HP and checkpoints.

In Cutter's Cry, cleanse Sludge after Sand Cyclone. The Giant Tunnel Worm dives after about 30 seconds on the surface. Step sideways out of the [Sand Pillar trail](https://www.youtube.com/watch?v=hmxpa6sFkbE&t=773s), then move away from the sand burst that marks Earthbreak. On the [Bottomless Desert dive](https://www.youtube.com/watch?v=hmxpa6sFkbE&t=816s), moving toward the rim reduces damage. Run back out after the pull before the worm emerges in the centre.

The model uses the most common charge, seven Sand Pillars at half-second intervals. The charge marks Earthbreak on the second pulse, three seconds before impact. That gives a player running at six yalms per second time to clear the 14.5-yalm blast radius from the center. Earthbreak lands half a second after the last pillar or four seconds after a center pull. The server alternates dives, though the [2017 run](https://www.fflogs.com/reports/b74qhYd6H1CxXyRJ#fight=11) shows repeated charges and a longer 20-pulse sequence before the third Earthbreak. That variant is not modeled because the events do not establish its path. The path, damage and warning placement are estimates. Check the overlapping sand warning at the emergence point in the 3.3 client.

The corridor worms share the name Sand Pillar for three attacks. Base 1565 uses action 959, base 1629 uses 956 and base 1630 uses 957. The latter two recur near 5.6 and 1.6 seconds in the archive. The nine-second rearm for 959 remains an estimate.

Cutter's Cry, Stone Vigil and Dzemael use the four boss coffer locations from each 3.3 zone with estimated equal-weight gear pools. Side coffers and exact retail drops still need confirmation.


### Haukke Manor and Brayflox's Longstop

Haukke uses a scripted director. Byte 0 is the number of unspent tiny keys. Byte 1 accumulates the green key, yellow key, bloody parchment and Lady Amandine flags (1, 3, 7, 15). The [objective order](https://ffxiv.consolegameswiki.com/wiki/Haukke_Manor#Objectives) differs from the text row order in client sheet `InstanceContentTextData` (1100 through 1103). The byte mapping is inferred from the 3.3 HUD behavior and needs a client check. Pick up two tiny keys, unlock one side door and keep the spare through the first boss. The green key objective should complete on pickup and stay checked when the Ivy Door opens. Verify the count stays at one through the yellow key, the parchment and an Amandine wipe.

The Manor Gate in Skeletons in Her Closet unlocks Haukke. Check that the return scene plays in the Central Shroud after victory. Inside, spend a tiny key per locked side door. The Claviger drops the green key. The last of the [Steward and Jester](https://www.youtube.com/watch?v=n8KhwmjBKII&t=146s) drops the parchment for the [stair barrier](https://www.youtube.com/watch?v=o7Twv-hKEtI&t=842s). The Sentry retreats at half health. In the [final room](https://www.youtube.com/watch?v=n8KhwmjBKII&t=219s), extinguish the lamps, avoid the candles and kill the handmaidens and sentry. Check that a wipe clears all four lamps.

The February 2017 FF Logs [Claviger](https://www.fflogs.com/reports/q463V1vy8WTx2rCb#fight=27), [Jester and Steward](https://www.fflogs.com/reports/q463V1vy8WTx2rCb#fight=31), [hall Sentry](https://www.fflogs.com/reports/q463V1vy8WTx2rCb#fight=32) and [Amandine](https://www.fflogs.com/reports/q463V1vy8WTx2rCb#fight=33) pulls agree with the 2019-2021 samples on HP. In order, the values are 17,904, 7,385, 8,116, 8,952 and 13,204. Claviger opens with Sweet Steel and Void Fire II before Dark Mist. Jester uses Ice Spikes and Blizzard while Steward uses Hell Slash and Soul Drain. The hall Sentry retreats at half HP. The final Sentry has 1,119 HP and also casts Stoneskin.

In the [longer Amandine pull](https://www.fflogs.com/reports/fDVBwJaxpHhMzbr9#fight=72), Fire fills gaps between Void Fire III and Void Thunder III. Across nine pulls with casts, the first Dark Mist starts at 52.7-55.4% HP. Four 746 HP lamp casters pulse Void Fire about every 10 seconds. The two 630 HP candles appear about 20 seconds apart. The [April 2021 pull](https://www.fflogs.com/reports/3hNbtM8YQczaR4k1#fight=43) shows both before the final trio. Other parties reached the trio first. Amandine can still take damage while the two 1,135 HP handmaidens and Sentry live.

The implementation uses timed candles at 40 and 60 seconds and a separate 30% add wave. These triggers, the lamp thresholds, fixed cooldowns, status durations and damage are estimates. The local 3.3 sheets supply action IDs, shapes and cast lengths. The handmaidens and final Sentry use observed repeats shorter than the sheet recast. The [Manor profiles](../data/encounterTimelines/dungeons/haukke/Manor.json) set observed corridor HP to 2,528 and maidservants to 1,264. Attack hounds and servitor's lanterns lacked samples and retain their previous settings.

The [November 2016 run](https://www.fflogs.com/reports/CbV8XrWM3mLcBv4z#fight=2) and six later pre-rework reports agree on boss HP where visible. The comparison excludes a fast clear from the timing sample. The [Longstop profiles](../data/encounterTimelines/dungeons/brayflox/Longstop.json) use 3,360 HP for nine roaming species observed in 2016. Later samples show 2,347 HP, used only for the roaming Violet Back. The Deep Jungle Coeurl and friendly goblins lacked HP samples.

| Encounter | Max HP | Checks |
| --- | ---: | --- |
| Great Yellow Pelican | 18,054 | Three 702 HP Violet Backs open with Poison Breath. Check Hammer Beak near 8 seconds, Numbing Breath near 80% and replacements at about a minute. |
| [Inferno Drake](https://www.fflogs.com/reports/CbV8XrWM3mLcBv4z#fight=3) | 19,558 | Tempest Biast has 6,018 HP. Look for Burning Cyclone (984), Levinshower (985) and Levinfang (519). |
| [Hellbender](https://www.fflogs.com/reports/CbV8XrWM3mLcBv4z#fight=4) | 19,558 | Bog Bubble, Eerie Light, Stagnant Spray and Effluvium begin around 6, 14.5, 22.5 and 29 seconds. Break the 501 HP bubble. Near 20%, Aiatar arrives with 10,030 HP, uses Touchdown and retreats at 70% displayed HP. |
| [Aiatar](https://www.fflogs.com/reports/CbV8XrWM3mLcBv4z#fight=6) | 33,099 | Check Dragon Breath near 6 seconds and Salivous Snap near 15. Expect Toxic Vomit near 65% and Granite Rain below 40%. The companion holding hate needs enough distance to pull Aiatar clear of the pool. |

The [July 2021 run](https://www.fflogs.com/reports/m13wTvJAGL27pzbR#fight=5) helps distinguish the bird variants and action IDs. Reinforcement composition varies. The implementation uses one bird of each color for vacant slots on subsequent calls. The timers, displayed HP gates, status durations and damage are estimates. The local 3.3 sheets supply action IDs, cast lengths and areas.

The Things We Do for Cheese unlocks Brayflox. The [Pathfinder and first gate](https://www.youtube.com/watch?v=nk0bvXIbBt4&t=70s) use ENpc 1004346, layout 4000399, ContentNpc 1 and a shared duty key. Talking to the Pathfinder must check the first objective before the gate opens. Repeat the talk and check that opening the gate leaves it checked.

The scripted director accumulates byte 0 as 1, 3, 7, 15 and 31 for the meeting, [Pelican clear](https://www.youtube.com/watch?v=nk0bvXIbBt4&t=249s), [Drake clear](https://www.youtube.com/watch?v=nk0bvXIbBt4&t=521s), [arrival in Dragonsleep](https://www.youtube.com/watch?v=nk0bvXIbBt4&t=1028s) and final kill. The client lists the first four text rows at 2400 through 2403. The byte assignment is inferred from other ARR duties and needs confirmation on a 3.3 HUD. Check that revisiting gates, optional rescues and wiping on Aiatar leave earlier objectives checked.

Between the first two bosses, [four Pathfinder rescues](https://ffxiv.gamerescape.com/wiki/Brayflox%27s_Longstop) each unlock one coffer if the goblin survives. The equipment pools use [listed rewards](https://ffxiv.consolegameswiki.com/wiki/Brayflox%27s_Longstop#Treasure_Coffers) and 3.3 item IDs. Each pool is assigned to a fixed layout for now. Check Whistle reinforcements, the Tempest Biast and Brayflox's Bang Toss. Check the [Frontblock seal](https://www.youtube.com/watch?v=80GF2SCqYcQ&t=157s), break the bubble and watch for [Aiatar joining Hellbender](https://www.youtube.com/watch?v=nk0bvXIbBt4&t=865s). Use the two Longstop gates before the final pull. Move Aiatar off the [poison pools](https://www.youtube.com/watch?v=nk0bvXIbBt4&t=1159s) to [stop the healing](https://forum.square-enix.com/ffxiv/threads/76821). Check that pools disappear on reset and victory.

The party tests stage the group together at each boss, skipping corridor travel. They use a Lancer, Gladiator, Archer and Conjurer at levels 28 and 32. Health, damage, timers and pool sizes are estimates. Check navigation, object targeting and animations with the client.

### Little Solace to Toto-Rak

The quest tests follow Dance Dance Diplomacy and Forest Friend through Buscarron's Druthers, Teteroon, Laurentius, Into the Beast's Maw and the return to the Waking Sands in Back from the Wood. The nearby side quests remain optional. The quest battle tests cover the wins in Brotherly Love and Nouveau Riche separately. Never Forget uses the chicken egg from Druthers House Rules. Its successful exchange runs with the inventory tests.

The [first terminal in the tank guide](https://www.youtube.com/watch?v=vk96OQZ9MU0&t=349s) shows a photocell still available after Coeurl dies. Each field takes four cells at activation. The [other run](https://www.youtube.com/watch?v=TO0Ov_JvBao&t=284s) shows the first field opening, and the [Graffias pull](https://www.youtube.com/watch?v=vk96OQZ9MU0&t=1084s) shows the pod ring and sealing warning. The [ARR guide](https://ffxivguild.com/ffxiv-arr-the-thousand-maws-of-toto-rak-dungeon-guide-a-realm-reborn/) describes the two Comesmites and the tail phase. The 3.3 sheets and layouts supply the actor identities, barrier states, action shapes and recasts. Eleven public FF Logs reports from August 2019 through November 2021 cover 12 pre-rework clears. Six clears include cast events. No direct patch 3.3 report was available.

Both [first](https://www.fflogs.com/reports/jrvNMLcfRXY31bGx#fight=7) and [second](https://www.fflogs.com/reports/jrvNMLcfRXY31bGx#fight=12) Coeurls have 6,545 HP. Acid Mist (1014) opens around one second, with repeat gaps of 6-19 seconds modeled at 13 seconds. The second fight adds two 490 HP Whips near 45%. They open with Slow (366) and can follow with Poison (364). Roaming Whips use 364. Regular enemies have 1,404 HP, Sticky Web barriers 327 and Fleshy Pods 595.

[Graffias](https://www.fflogs.com/reports/kP61qgb3YhMNRp2t#fight=21) has 10,948 HP. Realm Shaker, Silkscreen and Sticky Web open at roughly 5, 12 and 23 seconds. The [longer pull](https://www.fflogs.com/reports/fDVBwJaxpHhMzbr9#fight=40) shows repeated Web casts, both pairs of 700 HP Comesmites and three Deadly Thrusts. Tail Molt appears at 55.3-56.5% HP. The first Deadly Thrust starts about 2.7 seconds later. Breaking the 1,338 HP tail stops further Thrusts. The add thresholds (75% and 30%), Silkscreen phases, fixed recasts, damage, status durations, carrier assignments and floor boundaries are estimates.

Toto-Rak uses a scripted director. Byte 0 holds the photocell count. Byte 1 accumulates the two terminal flags, the Abacination chamber door and the Graffias clear (1, 3, 7, 15). The byte assignments are inferred from the 3.3 HUD, since the local captures lack this duty. Check in the client that the first pickup reads one and leaves both terminals unchecked, then verify the first check remains visible while collecting the next four cells.

The route test checks canceling an interaction, duplicate use, enemy drops, opening both fields, pod timing, wipe cleanup and treasure. A solo player damages each of the nine Sticky Webs, waits three seconds and finishes it off. The test checks that each web retains damage and aggro while the barrier is up and that its collision clears on death.

The test checks that Leaden stays active for six seconds on the slime and clears on dry ground, duty reset or exit. Enemy-applied Leaden keeps its own timer. A separate level 24 lancer runs into hearing range of enemy 1513702 and uses True Thrust. Both must take damage while the floor slow remains active.

The party test runs all three arenas at level 24 with three random seeds. It skips corridor travel and supplies the second set of cells. The Lancer focuses on the boss while the Gladiator, Archer and Conjurer handle secondary targets. For a client check, pick up the last cell after the first fight, watch the duty counter at each terminal, break a web from both sides and wipe during the tail phase. Check the shortcut and confirm that the South Shroud return scene plays only after victory.

A side coffer can use `availableOnEntry` instead of an encounter key. It requires a valid territory layout, a nearby player and exactly one reward source. A `table` produces loot rolls. A `directItem` gives one item to the opener and leaves the coffer usable if inventory insertion fails. In Tam-Tara, layout 2350008 gives a potion directly. The three unopened side coffers use an estimated shared equipment pool from the [open area listing](https://www.ffxivinfo.com/dungeons/the-tam-tara-deepcroft).

The six dungeon routes reference equipment by named encounter. See [the reference fixture](../tests/xiv_offline/chestReferences.json) for the item lists and their sources. Repeated encounters may share a list. This preserves the existing single equal-weight equipment draw. The references do not establish original 3.3 item weights, multiple simultaneous drops or side coffer contents.
