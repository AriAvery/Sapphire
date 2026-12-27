# Duty Finder and instance progression

## Adding a duty

1. Check the 3.3 sheet links. A registration carries a territory type. Look up `TerritoryType.ContentFinderConditionId`, then `ContentFinderCondition.InstanceContentId`. Check the reverse link through `InstanceContent.TerritoryType`. Using the condition row as the instance ID happens to work for some dungeons, but fails for trials.
2. Add the full quest row ID, instance content ID, unlock sequence and post-clear sequence to [dutyQuests.json](../data/dutyQuests.json). Quest storage uses the low 16 bits. A post-clear sequence of 255 makes a quest ready for turn-in. The quest script still owns dialogue and turn-in.
3. Implement encounter mechanics in [timelines](encounters.md). Set the instance state to `DutyFinished` on actual success. Only bound participants receive credit. Never give completion for an exit or a wipe. First-clear rewards use the beginner bonus fields. The sheet totals include other sources of experience and gil.
4. Extend [the duty suite](../tests/xiv_offline/DutyFinderTests.cpp). Check eligibility before the unlock, after reaching the objective, after a clear and after loading saved flags. Exercise an interrupted transfer and return to the original zone.

| Duty | Territory | Finder condition | Instance | Quest | Unlock → clear |
| --- | ---: | ---: | ---: | --- | --- |
| Sastasha | 157 | 4 | 4 | 66211, legacy 65781 | 3 → 255 |
| Tam-Tara | 164 | 2 | 2 | 66213 | 2 → 255 |
| Copperbell | 161 | 3 | 3 | 66196 | 3 → 4 |
| Bowl of Embers | 202 | 56 | 20001 | 65879 | 4 → 5 |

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

The three regional versions of Simply the Hest (65594–65596) open 10001. Each clear through 10013 opens the next entry. Duty Finder still applies its usual level and party checks. The independent quest unlocks for 10004 and 10009 remain intact.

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

| Query | DX9 entry → reader | DX11 entry → reader |
| --- | --- | --- |
| IsInstanceContentUnlocked | 8FFE30 → E31320 | 14062DAE0 → 140C9DF10 |
| IsInstanceContentCompleted | 8FFEC0 → E2CAD0 | 14062DB80 → 140C98940 |
| IsContentFinderUnlocked | 901230 → E2B3C0 | 14062F2B0 → 140C96B20 |
| Bit lookup | E27DF0 | 140C92A70 |

DX9 E27F00 reads unlocks at CharaPc +2360 and E27F90 reads clears at +2294 (decimal). Each array occupies 66 bytes. The general finder check scans the unlock banks. For an ID in a bank, subtract its first ID and use the low bit first within each byte. The banks have padding between the used ranges.

| Instance IDs | Byte offset | Bank size in bytes |
| --- | ---: | ---: |
| 30001–30038 | 0 | 28 |
| 1–46 | 28 | 18 |
| 10001–10014 | 46 | 10 |
| 20001–20042 | 56 | 6 |
| 40001–40012 | 62 | 2 |
| 50001–50005 | 64 | 2 |

DX9 F3EDAC and F3EDDE dispatch 0x2E2 to E4DE30 (clears) and 0x2E3 to E4DF10 (unlocks). The incremental actor controls at E5D939 and E5D9A6 use 0x82 and 0x83 respectively, with the instance content ID and a value of 1 to set the bit. The migration stores both arrays on each character. Login also reconstructs flags from active and completed quests for older saves.

| DX9 routine | Packet or lookup |
| --- | --- |
| ADB670, 85F890, E25E60 | InstanceContent +104 gives the territory. TerritoryType +36 gives the finder condition. |
| 860770, E9FA20 | 0x1F9 carries a 16-bit territory at payload offset 0. For 0x1FD the five 16-bit territories begin at offset 10. Options occupy bytes 4–8, including undersized at byte 6. |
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
| The Howling Eye | 20003 | howlingEye | Monolith cover, Razor Plumes, Aerial Blast and Eye of the Storm |

### Operation Archon through The Ultimate Weapon

| Quest | Content | Unlock step | Clear step | Return territory |
|---|---|---|---|---|
| Operation Archon (66572) | Cape Westwind (20007) | 4 | 5 | Western Thanalan (140) |
| Rock the Castrum (66672) | Castrum Meridianum (15) | 1 | 255 | Northern Thanalan (147) |
| The Ultimate Weapon (66060) | The Praetorium (16) | 2 | 3 | The Waking Sands (212) |

Cape Westwind uses the level 49 group trial. Rhitahtyn (4267191) opens alone. The [group trial timeline](https://github.com/Marmyte/cactbot/blob/main/docs/TimelineGuide.md) places the shield rotation at 80% HP, the gate reinforcement phase at 60% and Magitek Missiles at 40%. The two 7th Cohort Optios enter after 7.7 seconds even if damage pushes the boss into the final phase first. Defeating Rhitahtyn clears the duty.

Firebomb leaves a four-yalm hazard at the selected player's original position. Move away from [Rhitahtyn's position when the missile warning appears](https://ffxiv.guide/arr/rhitahtyn-sas-arvina). The invisible actor 4267205 casts the 15-yalm strike there while the boss continues fighting. Companions respond to the warning and avoid active fires. The client supplies the cast length and animation impact frames. Damage, the 18-second fire duration and the 2.5 seconds between warning and cast are estimates.

The two multi-floor duties use a reduced boss route. A completed encounter with a destination transfers living party members and sets the shortcut checkpoint. The two Livia phases and the two Ultima Weapon phases each share an arena. Exit appears after the last fight. The routes have no new treasure tables, vehicle sections or bespoke boss choreography. See the [progression audit](arr-progression.md) for verification limits.

### Company of Heroes through Garuda

Lord of Crags opens the Navel at sequence 2. Compare the [first jump](https://www.youtube.com/watch?v=j0P3W9h02zE&t=109s) and [second landing and heart](https://www.youtube.com/watch?v=3_ihK8OyzjU&t=165s). At 80% and 50% HP, Titan lifts off where he stands. He moves to the center while hidden. The warning ring appears about three seconds after takeoff, then Geocrush lands after a three-second cast. Titan pauses for about 1.7 seconds before moving again. The remaining platform radii are 23 and 20 yalms, based on the s1fa phase 3 and 4 collision meshes. Move away from the center for Geocrush but stay inside the warning ring. The heart has a 60-second deadline. Granite Gaol applies Fetters (292), interrupts casting and holds the prisoner in place. Break the gaol before Granite Sepulchre finishes its 15-second cast. The current penalty is 75% of the prisoner's maximum HP.

Both trials open with *Weight of a Whisper* (157). Listen for the change to *Weight of His Will* (158) during the first Geocrush warning. [Normal](https://www.youtube.com/watch?v=3_ihK8OyzjU&t=165s) goes straight to *Heartless* (160) on the second warning. [Hard](https://www.youtube.com/watch?v=2oF7b_YSKvg) adds *Weight of the World* (159) on the second warning and reaches *Heartless* on the third. The heart theme continues through Titan's return jump. *Under the Weight* (156) starts as he becomes targetable for Earthen Fury. Rejoining uses the current phase music. A wipe restores the opening track.

Both trials keep the same actor and party claim during Titan's jump. On the 3.3 DX11 client, timeline 1440 plays a short hop and timeline 140 can return to idle while the warning is still active. Timeline 4609 plays the full takeoff and holds Titan offscreen. The server moves him to center after lift-off. Timeline 4610 releases the airborne pose just before Geocrush (1437) takes over. After the heart breaks, 4610 supplies the landing on its own. Check that Titan leaves the platform once, stays out of sight until the landing animation, and returns with a red name.

Both trials use two bitmasks from the 3.3 Navel director. Byte 0 hides floor groups in the order of s1fa phases 1 through 5, followed by a combined copy of the first two. Start at `0x20` to hide the copy. Geocrush changes this to `0x23` and then `0x27`. Byte 1 lights the warning rings (`0x03` and `0x04`) and clears on landing. The two outer groups share the first ring. Both masks change in one director packet. A wipe restores the intact floor, and victory leaves the surviving floor in place.

The [Hard trial](https://www.thonky.com/final-fantasy-xiv/duties/the-navel-hard) uses three Geocrush jumps. The [estimated HP thresholds](https://www.allgamestaff.it/final-fantasy-xiv-a-realm-reborn/primals-the-navel-hard/) are 90%, 75% and 55%. The last jump warns with `0x08` and leaves a 16-yalm platform with floor mask `0x2F`. The heart attaches to Titan's chest using BNpcBase 1508 on Hard and 1507 on Normal. Breaking it triggers a separate jump before Earthen Fury without removing another ring.

Only the heart is targetable during the shield phase. After the heart breaks, Titan pauses for about 1.7 seconds, jumps and lands in the center about five seconds after the break. He braces for another 2.5 seconds before Earthen Fury. The floor stays the same size. The final rotation starts with Landslide, then Weight of the Land, two stomps and a gaol. Compare the [jump and final rotation](https://www.youtube.com/watch?v=3_ihK8OyzjU&t=205s) and the [normal trial guide](https://ffxiv.consolegameswiki.com/wiki/The_Navel). The intervals, HP and potencies are estimates.

[Landslide](https://www.youtube.com/watch?v=3_ihK8OyzjU&t=224s) locks its direction toward the chosen player when the cast starts. The warning, effect and rectangular hit area all start at Titan's feet. Landslide resists stun throughout the cast, including stuns that were already in flight. Action 650 uses Knockback row 3 for a 20-yalm push. The server sends the companion movement to the party leader and pauses navigation for the slide (estimated at 0.8 seconds). The client reports the player's position after collision. A grounded player survives contact with the rim. A drop of more than three yalms below the deck counts as a fall and prevents raising during the pull. That cutoff is an estimate. Companions use the reduced floor radius for support and simulate the descent because their navigation mesh still covers the outer rings.

The heart and Graffias's tail use separate targetable actors based on the 3.3 BNpcParts rows. The client floor animation, attached model parts, knockback and fall presentation still need in-game verification. The party simulations use a Lancer with a Gladiator, Archer and Conjurer. They skip corridor travel. The simulated Lancer switches to the heart and gaols and sidesteps Landslide. Both trials have a separate test that checks the client spawn slot during takeoff and landing, then hits two companions with Landslide. With party movement running, one lands at 23 yalms and the other falls at 25.2 yalms on the first reduced platform. Companion movement and skill selection run through the normal party AI.

In [Qarn](https://www.youtube.com/watch?v=q4GS1N9pMcI), step on the lit panel for Doom and interrupt Final Sting. Check the [Guardian and Adjudicator fights](https://www.youtube.com/watch?v=DKbGEtRC99k) for Soulstone respawns, heads on panels and Verge attacks. The route tests cover both choices at the scales. In [Cutter's Cry](https://www.icy-veins.com/ffxiv/cutters-cry-dungeon-guide), each sand passage remains usable after the first traveler. Move out for Ram's Voice and into the center for Dragon's Voice.

In the Eyes of Gods and Men, The Heretic among Us and History Repeating use simplified solo waves. Failure keeps the entry sequence. In Pursuit of the Past opens the Stone Vigil at sequence 3. The [cannons](https://www.justpushstart.com/blog/2013/09/09/final-fantasy-xiv-guide-stone-vigil-overview/2/) each target one window. Lady of the Vortex opens the Howling Eye at sequence 2. The return scenes run in Gridania (132) and Ul'dah (130), respectively.

The [Guardian pull](https://www.youtube.com/watch?v=q4GS1N9pMcI&t=265s) shows the body and Soulstone together. The [break and recovery](https://www.youtube.com/watch?v=aCcyJnOBxCE&t=446s) suggest a 20-second opening. The stone returns on recovery if the Guardian survives. Check the chest model while turning and after a second break.

Fort of Fear and Shadows Uncast provide independent paths to [Dzemael](https://ffxiv.consolegameswiki.com/wiki/Dzemael_Darkhold). The client layout lacks stationary boss spawns, so the encounter uses local layout IDs 70001301–70001305 and the 3.3 model rows. Stay on a terminal for four seconds. Bring the Eye into the active light and break Batraal's crystals.

In the normal Howling Eye (20003), Garuda uses the 3.3 departure and return timelines 1415 and 1416. The [first Shriek](https://www.youtube.com/watch?v=9ymKk7cRciQ&t=63s) comes from the north and the [second Shriek](https://www.youtube.com/watch?v=Jz1o5zXvXPc&t=151s) comes from the south. The first two waves send six and eight Razor Plumes from Garuda toward the pillars. An eight-plume wave comes from the rim when she returns to the center. Surviving plumes use Featherlance. The HP gates of 80%, 60%, 50% and 43%, wave timings and the three-second [Slipstream stun](https://ffxiv.consolegameswiki.com/wiki/The_Howling_Eye) duration are estimates.

Layouts 4246138–4246141 are passive monoliths with three sections each. The 3.3 client renders model m0092b0001 using BNpcState rows 26–29 for a full stack, two sections, one section and empty ground. Create uses State[2] and ActorControl 0x1F changes it in combat. Timelines 1713–1715 play the corresponding debris and sound. The last break also removes collision and cover.

[Friction and Wicked Wheel](https://ffxiv.consolegameswiki.com/wiki/The_Howling_Eye) and Featherlance remove one section per pillar hit. Ordinary attacks and the line-of-sight checks for [Shriek](https://ffxiv.guide/arr/garuda) and Song leave the pillars intact. The tank holds Garuda away from the stones while the damage dealers intercept the plumes. [Early plumes](https://www.youtube.com/watch?v=525wk9tUx3E&t=86s) gather briefly at Garuda before separating. Bind stops flight without delaying detonation. Outer plumes approach from the rim.

[Aerial Blast](https://www.youtube.com/watch?v=525wk9tUx3E&t=207s) counts all surviving sections, then destroys the pillars. The party takes damage even behind cover. [Tank mitigation](https://www.thecomfywizard.com/posts/encounter-garuda) still applies. The two-yalm cover radius, 100 HP per plume, departure stagger and Blast potency curve (1,000 with all twelve sections to 3,880 with none) are estimates for this server's level-44 combat model.

After Blast, layout 4246419 maintains Eye of the Storm at the arena center independently of Garuda's movement. Stay inside the twelve-yalm eye, step behind her for [Mistral Song](https://www.youtube.com/watch?v=Jz1o5zXvXPc&t=308s) and move to the far side of the eye for the next edge Shriek. The late cycle repeats until defeat or reset.

Isgebind uses the 3.3 takeoff (565), Cauterize (1026) and Touchdown (1027) animations. The [first two flights](https://www.youtube.com/watch?v=TDJLl3pUIyI&t=49s) cross one lane. In the [later flights](https://www.youtube.com/watch?v=TDJLl3pUIyI&t=174s), move out of two rounds of Sheet of Ice before dodging two perpendicular passes. Each lane is 20 yalms wide and 48 long. The dragon lands on the highest enmity target. The 85/60/40/20% thresholds, lane offsets, ice patch effect and 30-second lifetime are estimates. Check that the warning and flyby line up at the arena edges in the client.

In Dzemael Darkhold the [corridor Eye](https://www.youtube.com/watch?v=DyEdHt0dN14&t=159s) uses layout 4000401 and walks server path 4235920 in both directions. It can take damage while crossing a light, but it keeps moving and survives until the gate opens. The [pre-rework mechanics](https://ffxiv.consolegameswiki.com/wiki/Dzemael_Darkhold) give players in the light Crystal Veil (322), reducing ordinary incoming damage by 80%. Eyes on Me hits for 101 there and 1,001 outside. The seven nine-yalm zones use the centres of r1r1 gimmicks 4297121–4297127.

Bring the boss into the lit area to remove Invincibility (325). The [dimming warning](https://www.youtube.com/watch?v=DyEdHt0dN14&t=805s) gives about 12 seconds to get ready to move. The first light switches about 68 seconds after the pull, then every 62 seconds. These timings, the order of the four lights, the patrol starting point and the pulse intervals are estimates. The boss starts at the end of path 4247131. All four lights return [after the kill](https://www.youtube.com/watch?v=DyEdHt0dN14&t=1003s). Check the glow and warning in the client when crossing to another light.

In Cutter's Cry, cleanse Sludge after Sand Cyclone. The Giant Tunnel Worm dives after about 30 seconds on the surface. Step sideways out of the [Sand Pillar trail](https://www.youtube.com/watch?v=hmxpa6sFkbE&t=773s), then move away from the sand burst that marks Earthbreak. On the [Bottomless Desert dive](https://www.youtube.com/watch?v=hmxpa6sFkbE&t=816s), moving toward the rim reduces damage. Run back out after the pull before the worm emerges in the centre.

The server alternates these dives. The order, path, damage and timings are estimates. Check the transition from dive timeline 1269 to Earthbreak (531) in the 3.3 client, especially the sand warning at the emergence point.

Health, damage and timings are estimates. Cutter's Cry, Stone Vigil and Dzemael use the four boss coffer locations from each 3.3 zone with estimated equal-weight gear pools. Side coffers and exact retail drops still need confirmation.


### Haukke Manor and Brayflox's Longstop

Haukke uses a scripted director. Byte 0 is the number of unspent tiny keys. Byte 1 accumulates the green key, yellow key, bloody parchment and Lady Amandine flags (1, 3, 7, 15). The [objective order](https://ffxiv.consolegameswiki.com/wiki/Haukke_Manor#Objectives) differs from the text row order in client sheet `InstanceContentTextData` (1100 through 1103). The byte mapping is inferred from the 3.3 HUD behavior and needs a client check. Pick up two tiny keys, unlock one side door and keep the spare through the first boss. The green key objective should complete on pickup and stay checked when the Ivy Door opens. Verify the count stays at one through the yellow key, the parchment and an Amandine wipe.

The Manor Gate in Skeletons in Her Closet unlocks Haukke. Check that the return scene plays in the Central Shroud after victory. Inside, spend a tiny key per locked side door. The Claviger drops the green key. The last of the [Steward and Jester](https://www.youtube.com/watch?v=n8KhwmjBKII&t=146s) drops the parchment for the [stair barrier](https://www.youtube.com/watch?v=o7Twv-hKEtI&t=842s). The Sentry retreats at half health. In the [final room](https://www.youtube.com/watch?v=n8KhwmjBKII&t=219s), extinguish the lamps, avoid the candles and kill the handmaidens and sentry. The [Manor guide](https://ffxiv.guide/arr/haukke-manor) informed the phase thresholds. Check that a wipe clears all four lamps.

The Things We Do for Cheese unlocks Brayflox. The [Pathfinder and first gate](https://www.youtube.com/watch?v=nk0bvXIbBt4&t=70s) use ENpc 1004346, layout 4000399, ContentNpc 1 and a shared duty key. Talking to the Pathfinder must check the first objective before the gate opens. Repeat the talk and check that opening the gate leaves it checked.

The scripted director accumulates byte 0 as 1, 3, 7, 15 and 31 for the meeting, [Pelican clear](https://www.youtube.com/watch?v=nk0bvXIbBt4&t=249s), [Drake clear](https://www.youtube.com/watch?v=nk0bvXIbBt4&t=521s), [arrival in Dragonsleep](https://www.youtube.com/watch?v=nk0bvXIbBt4&t=1028s) and final kill. The client lists the first four text rows at 2400 through 2403. The byte assignment is inferred from other ARR duties and needs confirmation on a 3.3 HUD. Check that revisiting gates, optional rescues and wiping on Aiatar leave earlier objectives checked.

Between the first two bosses, [four Pathfinder rescues](https://ffxiv.gamerescape.com/wiki/Brayflox%27s_Longstop) each unlock one coffer if the goblin survives. The equipment pools use [listed rewards](https://ffxiv.consolegameswiki.com/wiki/Brayflox%27s_Longstop#Treasure_Coffers) and 3.3 item IDs. Each pool is assigned to a fixed layout for now. Check Whistle reinforcements, the Tempest Biast and Brayflox's Bang Toss. Check the [Frontblock seal](https://www.youtube.com/watch?v=80GF2SCqYcQ&t=157s), break the bubble and watch for [Aiatar joining Hellbender](https://www.youtube.com/watch?v=nk0bvXIbBt4&t=865s). Use the two Longstop gates before the final pull. Move Aiatar off the [poison pools](https://www.youtube.com/watch?v=nk0bvXIbBt4&t=1159s) to [stop the healing](https://forum.square-enix.com/ffxiv/threads/76821). Check that pools disappear on reset and victory.

The party tests stage the group together at each boss, skipping corridor travel. They use a Lancer, Gladiator, Archer and Conjurer at levels 28 and 32. Health, damage, timers and pool sizes are estimates. Check navigation, object targeting and animations with the client.

### Little Solace to Toto-Rak

The quest tests follow Dance Dance Diplomacy and Forest Friend through Buscarron's Druthers, Teteroon, Laurentius, Into the Beast's Maw and the return to the Waking Sands in Back from the Wood. The nearby side quests remain optional. The quest battle tests cover the wins in Brotherly Love and Nouveau Riche separately. Never Forget uses the chicken egg from Druthers House Rules. Its successful exchange runs with the inventory tests.

The [first terminal in the tank guide](https://www.youtube.com/watch?v=vk96OQZ9MU0&t=349s) shows a photocell still available after Coeurl dies. Each field takes four cells at activation. The [other run](https://www.youtube.com/watch?v=TO0Ov_JvBao&t=284s) shows the first field opening, and the [Graffias pull](https://www.youtube.com/watch?v=vk96OQZ9MU0&t=1084s) shows the pod ring and sealing warning. The [ARR guide](https://ffxivguild.com/ffxiv-arr-the-thousand-maws-of-toto-rak-dungeon-guide-a-realm-reborn/) describes the two Comesmites and the tail phase. The 3.3 sheets and layouts supply the actor identities, barrier states, action shapes and recasts. Carrier assignments, HP, damage, floor boundaries and trigger timings are estimates.

Toto-Rak uses a scripted director. Byte 0 holds the photocell count. Byte 1 accumulates the two terminal flags, the Abacination chamber door and the Graffias clear (1, 3, 7, 15). The byte assignments are inferred from the 3.3 HUD, since the local captures lack this duty. Check in the client that the first pickup reads one and leaves both terminals unchecked, then verify the first check remains visible while collecting the next four cells.

The route test checks canceling an interaction, duplicate use, enemy drops, opening both fields, pod timing, wipe cleanup and treasure. A solo player damages each of the nine Sticky Webs, waits three seconds and finishes it off. The test checks that each web retains damage and aggro while the barrier is up and that its collision clears on death.

The test checks that Leaden stays active for six seconds on the slime and clears on dry ground, duty reset or exit. Enemy-applied Leaden keeps its own timer. A separate level 24 lancer runs into hearing range of enemy 1513702 and uses True Thrust. Both must take damage while the floor slow remains active.

The party test runs all three arenas at level 24 with three random seeds. It skips corridor travel and supplies the second set of cells. The Lancer focuses on the boss while the Gladiator, Archer and Conjurer handle secondary targets. For a client check, pick up the last cell after the first fight, watch the duty counter at each terminal, break a web from both sides and wipe during the tail phase. Check the shortcut and confirm that the South Shroud return scene plays only after victory.

A side coffer can use `availableOnEntry` instead of an encounter key. It requires a valid territory layout, a nearby player and exactly one reward source. A `table` produces loot rolls. A `directItem` gives one item to the opener and leaves the coffer usable if inventory insertion fails. In Tam-Tara, layout 2350008 gives a potion directly. The three unopened side coffers use an estimated shared equipment pool from the [open area listing](https://www.ffxivinfo.com/dungeons/the-tam-tara-deepcroft).

The six dungeon routes reference equipment by named encounter. See [the reference fixture](../tests/xiv_offline/chestReferences.json) for the item lists and their sources. Repeated encounters may share a list. This preserves the existing single equal-weight equipment draw. The references do not establish original 3.3 item weights, multiple simultaneous drops or side coffer contents.
