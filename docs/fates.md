# Regional FATEs

The server discovers version 31 encounters under `data/encounterTimelines/fates/<territory internal name>/`. Central Shroud is territory 148, folder `f1f1`. Reconfigure CMake after changing data so the runtime copy is up to date.

## ARR rotation coverage

The 17 outdoor rotations contain 426 timelines, including 24 item collection events and 10 local escorts. The count uses distinct FATE IDs. Sister Crustacean (235 and 649) and Tender Buttons (290 and 650) each have two client entries at the same location. The overlap check prevents both versions from running together.

Steel Reign has twelve possible locations across the four Shroud zones. A successful rotation draw starts an hour-long cooldown shared by all twelve sites in the server process. Restarting the process resets this timer.

Legacy of Allag uses credits for 599 and 578, then 558 and 508.

| Region | Timelines by territory |
| --- | --- |
| Black Shroud | Central 33, East 30, South 29, North 25 |
| La Noscea | Middle 22, Lower 18, Eastern 31, Western 26, Upper 19, Outer 15 |
| Thanalan | Western 22, Central 20, Eastern 27, Southern 34, Northern 16 |
| Coerthas Central Highlands | 41 |
| Mor Dhona | 18 |

The 3.3 Fate sheet supplies IDs, levels, sync ceilings and range IDs. The planevent layer supplies the cylinder, fixed targets and pickup layouts. Enemy waves borrow local spawn templates and can override the enemy type and name. Positions use nearby creature spawn sites where possible. Some events use offsets around the objective or arena center. The director replenishes empty slots every 12 seconds. Most combat waves require three times the opening population in defeats.

In a defense event, the first living friendly participant with a `failFate` outcome draws the initial attack of each enemy spawned by a director wave. Defeating that participant fails the event. Direct spawns can name a target with `engageActor`. In collection events, players speak to the collector to start the event, gather items from enemies or pickup points, then return to the collector to turn them in.

All ten escorts wait for a player to accept the starter’s prompt. The first kill lets the protected NPC move. Clear all three ambushers and keep the NPC alive until it reaches the exit. These routes cover short segments inside the starting cylinder. The client layouts provided the starting actors but no full travel paths. The endpoint and ambush positions are authored locally. If navigation stalls for 20 seconds the NPC walks directly to the endpoint.

Nine [tribal dailies](tribal-quests.md) award delivery items on credit for a specific FATE.

Regional timelines approximate HP, rewards, spawn cadence and defeat quotas. Some enemies use a related species or regional variant. Most encounters rotate independently. Stay Frosty uses a snowman defense against waves of imps. The treant snow mechanic is absent. Pounding Rice, Pounding Hearts uses a mortar and wild opo-opos without the cyclops attack sequence.

The manager only rolls the first stage of a chain independently. A later stage requires a scheduled handoff, and the opener waits until all its possible descendants finish and cool down. Delays outside Behemoth use an estimated ten seconds.

| Chain | After success | After failure |
| --- | --- | --- |
| [Svara](https://ffxiv.consolegameswiki.com/wiki/Svara%27s_Fear) | Flight → Fear → Fall (501 → 502 → 503) | Fear → [Fury](https://ffxiv.gamerescape.com/wiki/Svara%27s_Fury) (504) |
| [Highbridge](https://ffxiv.gamerescape.com/wiki/Attack_on_Highbridge%3A_Prelude) | Prelude → Act I → Act II → Act III (191–194) | [Act I](https://ffxiv.consolegameswiki.com/wiki/Attack_on_Highbridge%3A_Act_I), [Act II](https://ffxiv.gamerescape.com/wiki/Attack_on_Highbridge%3A_Act_II) or [Act III](https://ffxiv.gamerescape.com/wiki/Attack_on_Highbridge%3A_Act_III) → Denouement (195) |
| [Dark Devices](https://ffxiv.gamerescape.com/wiki/Dark_Devices_-_The_End) | The Plea → The Bait → The Switch → The End (643–646) | Chain ends |
| [North Tidegate](https://ffxiv.gamerescape.com/wiki/Gauging_North_Tidegate) and [South Tidegate](https://ffxiv.consolegameswiki.com/wiki/Breaching_South_Tidegate) | Gauging → Breaching (568 → 569 or 570 → 571) | Chain ends |
| [Redbelly Hive](https://ffxiv.consolegameswiki.com/wiki/Keeping_the_Hive) | Breaching → Clearing → Defending → Keeping (159–162), then alternate Defending and Keeping | Return to rotation after cooldown |

Only a started event can trigger a failure branch. In the [skill audit](capture-audit/fate-skills.csv), `requires_success` lists alternative successful predecessors. For example, either 160 or 162 can schedule 161. These transitions do not change town vendors or access.

Talk to the engineer for [Svara’s Flight](https://ffxiv.consolegameswiki.com/wiki/Svara%27s_Flight), the Brass Blade for [Highbridge’s Denouement](https://ffxiv.gamerescape.com/wiki/Attack_on_Highbridge%3A_Denouement), and Addison then Milburh for the first two [Dark Devices](https://ffxiv.consolegameswiki.com/wiki/Dark_Devices_-_The_Bait) stages. A handoff makes the next starter available. A player must still accept the prompt. Declining leaves it available for another attempt.

The 426 timelines have 47 non-collection starters, 24 collectors and 355 immediate starts. Twelve non-collection starters also have dialogue during the fight. Target a waiting starter within six yalms to open the introduction. For example, target the Amajiina & Sons Draughtsman for Core Blimey in Northern Thanalan. Confirm to begin. If you decline, clear your target and select the starter again. To hand in items, target the collector with items ready. Keeping the same target does not repeatedly open a dismissed prompt. The offline shortcut `!fate interact` opens the same scene as talking to the starter. A waiting starter can be reached from outside the combat circle within six yalms. This does not extend combat or reward eligibility.

The audit used raw 3.3 Fate fields, FateEvent widgets and placed actors. The generated Fate structure has a different row width. Field 13 alone can miss a starter or point to a boss, as in [Peeping Ja](https://ffxiv.gamerescape.com/wiki/Peeping_Ja). Two [Moonfire](https://ffxiv.gamerescape.com/wiki/The_Sarong_Song) starters (913 and 915) use the chaperone template from 918 six yalms west of each center because the seasonal layouts were unavailable. Spandy Balidet (598) stays automatic pending stronger evidence. The linked kobold deacon is over 400 yalms away and no matching prompt was found.

Svara's Fear uses Thrustaevis (name 657, [Coerthas base 398](https://www.fflogs.com/reports/jrvNMLcfRXY31bGx#fight=16)) with the level 38 aevis template. Lunge, Electric Velitation and the basic attack match [Thrustaevis elsewhere](https://ffxivguide.akurosia.org/hw/the-churning-mists.html). Their schedule comes from the related downy aevis in Flight.

Behemoth and 15 seasonal pairs require a successful first stage. The manager reserves the next site and waits for the delay, capacity and overlap checks before starting it. Failure ends these pairs. Leaving the zone empty clears the queue. The seasonal pairs use an estimated ten-second delay. They cover [Anubys Assault](https://www.gameskinny.com/tips/ffxiv-wonder-and-lightning-guide/), [Brick by Brick](https://ffxiv.gamerescape.com/wiki/Brick_by_Brick) and [Embiggened Spriggans](https://ffxiv.gamerescape.com/wiki/Embiggened_Spriggans). The two Brick by Brick outcomes use distinct opener IDs at the same site. Their original odds are unknown.

Two more encounters use local combat adaptations because their original battle actors were unavailable. In **A Man Rides Through** (541), defeat an iron giant and two iron claws. The five **Gloria in Eggcelsis** locations (717 to 720 and 722) use a stationary egg and two spriggans. Destroy the egg using ordinary attacks. The seasonal suit mechanic is absent.

## FATE enemy combat

The [actor and skill audit](capture-audit/fate-skills.csv) covers all 426 timelines. The review now includes 772 hostile skill assignments across 351 FATEs and 230 basic attack profiles across 223 FATEs. The Storm Sergeant also uses Overpower. The two sets overlap. There are 359 events with explicit combat rules. Of the 67 without them, 30 have seasonal progression, four have static targets and 33 lack sufficient evidence for new mechanics. Each row represents a distinct hostile NPC name and base in a territory and FATE. The server applies the same profile to the initial spawn and its replacements. A profile changes the ordinary swing. Scheduled skills use a separate timer and an explicit base ID so they cannot leak to a different variant. The original unscoped rules for three events remain in place.

### Sources and confidence

The installed 3.3 client supplies the action IDs, ranges, targeting, cast times, models and battalions. The first historical comparison window is June 7 through September 26, 2016 UTC. The two [June 21](https://www.fflogs.com/reports/QgmJBMzhcrx7kT2H) [uploads](https://www.fflogs.com/reports/c1kwTV6MzpxCHFNj) share three ARR field fights. They did not identify a matching FATE enemy. The public API restricted archived event access and some zone searches timed out, especially Middle La Noscea. The comparison extends to nearby patches for context. Later public event samples supply attack choices, status IDs and approximate cadence. No modern HP or reward values were imported.

* `actor_report` gives a fight with matching territory, NPC name and base. It favors the date nearest 3.3. An empty date means the report had no usable calendar timestamp. `title_match_report` is weaker evidence from local historical summaries with a matching fight name and a unique matching base in the report. An NPC can also appear outside a FATE.
* `hw_name_report` records a Heavensward-era name and zone match nearest to the window. Older report IDs often differ from the client base ID. `hw_report_skill_overlap` lists assigned actions present in the report-wide ability list by name and ID. This can include player abilities and other fights. For example, [Aermswys](https://www.fflogs.com/reports/6xTbDY3npdQcaZ2G#fight=75) appears in April 2016 and [Ze Bu](https://www.fflogs.com/reports/CAXaD7wkWfjbM2JB#fight=160) in October. Individual casts cannot be attributed from these lists.
* `cast_examples` lists matching casts or cast starts by action ID and date. Append the report reference to `https://www.fflogs.com/reports/`. Identical timing sequences count once when estimating cooldowns. Timings use local defaults for sparse or variable samples. Delays, cooldowns, HP gates, status durations and potencies are estimates.
* `profile_overlap` and `zone_guide_overlap` indicate agreement with the [local enemy catalogue](capture-audit/enemy-skills.md) and [regional attack lists](https://ffxivguide.akurosia.org/arr/east-shroud.html). Some entries rely on these alone. `without_direct_cast` includes skills mapped from related encounters, guides, helper actors or other sites.
* `profile_basis` records the follow-up review of 39 combat profiles and four static targets. Shared base and shared model entries are inferences from related 3.3 actors. Model matches also use equipment and species checks. [Yellow-bellied Greenbacks](https://ffxiv.consolegameswiki.com/wiki/Yellow-bellied_Greenbacks) uses the hostile [Yellowjacket Recruit](https://www.fflogs.com/reports/GT2ctgjz9FvnrPWh#fight=37). The gates, lumber, toolboxes and airstones in 159, 498, 587 and 633 cannot move or swing. `follow_up` and `requires_success` give the success links. The table above lists failure branches.

### Boss mechanics

[Odin](https://www.mtgames.jp/ff14/mob/e/MOB-3f6f1a06fef3.html) and [both Behemoth stages](https://www.mtgames.jp/ff14/mob/e/MOB-19111dea70a5.html) each have a 30-minute limit. These limits come from encounter references. The 3.3 sheet does not specify the limit. Respawn cooldowns remain accelerated for offline play.

A [March 2014 player account](https://forum.square-enix.com/ffxiv/threads/150191) describes enmity-based group credit and the gold/silver/bronze payouts of 5/1/0. Steel Reign awards Odin's Mantle (6164), and only the final Behemoth stage awards Behemoth Horn (6155). The installed 3.3 Item sheet confirms both IDs. Exact scoring thresholds remain unknown. The offline implementation compares positive party or solo enmity to the strongest group and uses the existing 50% and 25% rating boundaries.

* [Steel Reign](https://ffxiv.consolegameswiki.com/wiki/Steel_Reign) uses Odin base 882 riding Sleipnir (3.3 mount 42) at all twelve sites. [The North Shroud fight](https://www.fflogs.com/reports/yFz9tQZ3Djnmrv1W#fight=275) supplies the common rotation. Zantetsuken starts at 5% displayed HP and takes 30 seconds. A completed cast deals current HP as damage within range.
* [Gungnir](https://ffxiv.gamerescape.com/wiki/Guide%3ASteel_Reign) snapshots one participant's position, increasing to up to three at 40% HP. Action 778 casts for two seconds. Four seconds later, targetable 500 HP spears land at those positions. Hopelessness (786) applies a cleansable Bind within 20 yalms. A five-yalm bleeding field (1351) follows after 2.1 seconds. Stacked players keep distinct spears. Crossing the threshold during flight lets the first throw land before the spread starts. Defeating a spear removes its effects without advancing the FATE. Overlapping active fields maintain Bleed without restoring a dispelled Bind. The 81.2-second opener, 59.5-second repeat, HP threshold, spear HP, effect durations and damage are estimates.
* Behemoth retreats at half HP in [the first encounter](https://www.fflogs.com/reports/Hr2aLjzRW4yFCZpm#fight=19) even after a lethal hit. A successful retreat schedules [the second encounter](https://www.fflogs.com/reports/Hr2aLjzRW4yFCZpm#fight=20) 42 seconds later at half HP. After credit the original Behemoth drops enmity and runs untargetable along the Coerthas navigation mesh toward the Dominion. The run uses an estimated 9.5 yalms per second and continues through cells without players. The first actor leaves at the handoff and the second spawns at its own layout. The retreat preserves half HP. The stages share the existing total damage budget of 63,000 HP. Charybdis uses separate four-second helper casts that can overlap the boss's attacks. These use the invisible 3.3 helper model 480 from BNpcBase 570. The second stage adds Wild Horn, Trounce and [Ecliptic Meteor](https://ffxiv.consolegameswiki.com/wiki/He_Taketh_It_with_His_Eyes). Behemoth survives at one HP until Meteor resolves. Meteor attempts to leave each target at one HP.
* [Gorgimera](https://ffxiv.consolegameswiki.com/wiki/Go%2C_Go%2C_Gorgimera) uses Lion's Breath and both voices. [Lazy Laurence](https://www.fflogs.com/reports/LqvjB8VXr1ntaHw4#fight=28) cycles through Acid Mist variants. The sequence is an approximation.
* [Training Day](https://www.fflogs.com/reports/za2wR3LfGQZkbX4K#fight=20) gives Miraudont his own True Thrust while preserving the recruit's existing attacks.

Run `python -B tests/xiv_offline/testFateSkills.py` from the Sapphire root to check the table, hostile actor bindings, timers and finishers. Run the server smoke test with `XIV_FATE_TEST_ONLY=1` in an isolated stage for the anole wave profile, shared Steel Reign cooldown, mounted Odin, Gungnir targeting with one through four eligible players, overlap, flight, exclusion and cleanup, group credit and rank payouts, Zantetsuken threshold, Behemoth movement across inactive cells, Charybdis spawn packets, the handoff and finisher, and seasonal links.

## Completion XP

Each timeline's `fate.exp` is the gold completion reward at a 100% launcher rate before the Armoury bonus. The event's level and identity determine this value. Level sync limits participation and combat level. It does not substitute the player's unsynced level into the reward table.

| FATE | Level | Base XP | At 200% before Armoury |
| --- | ---: | ---: | ---: |
| Thwack-a-Mole | 6 | 450 | 900 |
| Attack on Highbridge, Prelude | 26 | 1,137 | 2,274 |
| Attack on Highbridge, Act III | 26 | 4,550 | 9,100 |
| Svara's Flight | 38 | 3,290 | 6,580 |
| Svara's Fall | 38 | 9,400 | 18,800 |
| East Meets Worst | 49 | 6,960 | 13,920 |
| Dark Devices, The End | 49 | 13,920 | 27,840 |
| Go, Go, Gorgimera | 49 | 17,400 | 34,800 |

The server applies the medal percentage first, then the FATE XP rate, rounding down at each step. [Fate.cpp](../src/world/Fate/Fate.cpp) passes this amount to [PlayerMgr](../src/world/Manager/PlayerMgr.cpp). If the player has a higher combat class, the [patch 3.0 Armoury bonus](https://na.finalfantasyxiv.com/lodestone/topics/detail/8fe819184fa9f441fe018c134584e3bd75a7a4d1) adds 100% below level 50 or 50% from level 50 until the cap. A level 49 alt with gold credit for East Meets Worst at 200% can therefore earn 27,840 XP. Monster kills pay separately.

### Sources and confidence

These are estimates for 3.3. The available 3.3 XML exports had no server FATE reward packets (0x2EB) to establish exact payouts. The regional community tables cover [La Noscea](https://ffxiv.consolegameswiki.com/wiki/La_Noscea_FATEs), [the Shroud](https://ffxiv.consolegameswiki.com/wiki/The_Black_Shroud_FATEs), [Thanalan](https://ffxiv.consolegameswiki.com/wiki/Thanalan_FATEs), [Coerthas](https://ffxiv.consolegameswiki.com/wiki/Coerthas_FATEs) and [Mor Dhona](https://ffxiv.consolegameswiki.com/wiki/Mor_Dhona_FATEs). Match by name and zone, checking level for repeated names. The seasonal Tower of Power and the Coerthas boss have different rewards.

Where lists disagree, the positive event-specific Gamer Escape values take precedence for chain steps and rare bosses. See [Northern Thanalan](https://ffxiv.gamerescape.com/wiki/Category%3ANorthern_Thanalan_FATE), [Coerthas Central Highlands](https://ffxiv.gamerescape.com/wiki/Category%3ACoerthas_Central_Highlands_FATE), [South Shroud](https://ffxiv.gamerescape.com/wiki/Category%3ASouth_Shroud_FATE) and [Western La Noscea](https://ffxiv.gamerescape.com/wiki/Category%3AWestern_La_Noscea_FATE). All twelve [Steel Reign](https://ffxiv.gamerescape.com/wiki/Category%3ACentral_Shroud_FATE) locations use the same award. The community wiki lists a positive reward for [The Mandragoras](https://ffxiv.consolegameswiki.com/wiki/The_Mandragoras), where Gamer Escape lists zero.

383 timelines use event figures, including seasonal estimates such as the reported endpoints of [Brick by Brick](https://ffxiv.gamerescape.com/wiki/Brick_by_Brick) and individual rewards for [Armored Beast](https://ffxiv.gamerescape.com/wiki/Lightning_Strikes_-_Armored_Beast) and [The Sarong Song](https://ffxiv.gamerescape.com/wiki/The_Sarong_Song). For multilevel events with just one listed reward, the displayed level or the listed gil and seals identify the likely variant. The other 43 timelines use ordinary same-level rewards pending better evidence. Their IDs are 291, 532-536, 538, 657-658, 674-676, 681-690, 693-696, 698-699, 701, 703-706, 708-709, 932 and 935-941.

## Rotation and ownership

The optional [territory rotation file](../data/encounterTimelines/fates/f1f1.json) sits next to the zone folder. All three fields are required when the file is present. A missing file uses the defaults. An invalid file logs an error and uses the same defaults.

| Field | Default | Meaning |
| --- | --- | --- |
| `maxActive` | 4 | Maximum number of preparing and active events together |
| `intervalMs` | 20000 | Time between draws when a slot is open, at least one 250 ms update |
| `levelAllowance` | 5 | Level allowance for preferring suitable FATEs on an empty map |

Ordinary draws prefer eligible events that have been absent longest, including across zone re-entry. An empty map breaks ties in favor of a player within the level allowance and at or below the sync ceiling. Remaining ties are random. When all occupied slots are waiting for players, the last slot is reserved for an automatic start during ordinary draws. Queued chain stages still have priority. Steel Reign retains its random draw and shared cooldown. The scheduler skips disabled events, cooldowns and arenas that overlap a running event in both horizontal range and height.

[FateMgr](../src/world/Manager/FateMgr.cpp) owns the territory rotation, registration, participation and cleanup. Each [Fate](../src/world/Fate/Fate.cpp) holds one run's objective and player records. [Collection interactions](../src/world/Fate/FateCollection.cpp) and [client packets](../src/world/Network/Util/FatePacket.cpp) are separate. Author waves, protected NPCs, defeat effects and other encounter mechanics in the timeline.

## Authoring

- Put one definition per FATE in the zone folder. Use a cylinder in world units. Its height is measured from the center in each direction. The FATE ID, level, sync ceiling and range layout ID come from the 3.3 Fate sheet. The centers and extents come from matching the range IDs to the zone's planevent layers.
- The director is a timeline actor with no entity, position or controller. Use its phases and schedules for opening spawns, cadence and population limits. An ordinary actor timeline can drive individual combat mechanics. Leave lockout disabled.
- Use `bNpcSpawn` for a named dormant layout. `engageActor` starts combat with an already present actor. See [Training Day](../data/encounterTimelines/fates/f1f1/136.json) for a protected recruit and an officer.
- A director's `bNpcSpawner` uses an absolute XYZ position per slot. Each spawn has its own entity ID. Set `spawnLayouts` to supply a layout ID for each slot, including repeated IDs. The source template supplies the base and name unless the actor overrides `baseId` and `nameId`. Wave actors default to the event level unless they specify `level`. Direct spawns keep their layout level by default. To place an actor at a different location, set both `level` and `binding.position`. The encounter creates a local copy with that home position. A positioned actor can also specify `baseId` and `nameId` together. See [Sleep Tight](../data/encounterTimelines/fates/f1f1/139.json) for three concurrent enemy groups.
- Set `binding.reserveLayout` only when a FATE owns a layout that would otherwise spawn in the open world. Borrowed templates do not need a reservation.
- Set `onDefeat` on each actor template that affects the objective or spawns another wave. Omit it for supporting actors with no defeat effect. The encounter resolves each defeat by entity, so generations can share a client layout.
- `ambientActions` selects actors by name ID within the event. An optional `fallbackPotency` applies only when the normal action lookup has no usable effects. It leaves the global action table unchanged.
- Set `fate.start` to `immediate`, `proximity` or `interaction`. Immediate events begin when selected. The other modes require `fate.startLayout` pointing to an initial friendly actor. The starter can accept a start command in both modes. Proximity also starts the director when a living player enters the arena. A waiting encounter expires after one duration.
- With `completion.type` set to `defeatCount`, set `completion.count` to the required total. At least one actor must grant progress. For a single boss, set `completion.trackHpLayout` to the boss template's layout to show damage taken as progress. The boss still needs an `advanceFate` action.
- For non-collection `interaction` starts, set `fate.introDialogue` to a yes/no FateEvent row. Set `fate.activeDialogue` only if the starter has a separate line during combat. Confirming sends `FATE_START` for the live actor. Opening the scene alone leaves the event waiting.
- For a local escort, use an interaction starter with a positioned, mobile friendly actor and a `failFate` defeat action. Set `completion.escortPathId` to the route and `completion.count` to the required defeat points plus one for arrival. Use a single ambush without looping.
- With `completion.type` set to `deliverItems`, the starter also accepts deliveries. Set `item` to the EventItem ID, `object` to the EObj base ID, and `nodes` to the pickup layouts and positions. The five `dialogue` entries select FateEvent rows for the introduction, request, empty inventory and the two corresponding cases during the grace period.
- Supply at least four distinct pickup layouts for a collection. For a single reusable object, supply one layout and a positive `completion.reuseSeconds`. The Heavensturn mortar allows each player one pickup every four seconds.
- Duration, cooldown and `graceSeconds` are seconds. Timeline offsets and intervals are milliseconds.

## Enemy HP

Set `hpScaling` on a FATE enemy to select its curve. By default, `hp` is its maximum at four contributors. To preserve an existing encounter's HP thresholds, supply a separate four-player value, as in Behemoth's `"hpScaling": {"curve": "boss", "baseHp": 211128}`. Each phase starts at the same fraction of maximum HP as its original `initialHp` and `hp` specify. Omit `hpScaling` for fixed HP, including friendly actors. The defeat action and `completion.trackHpLayout` do not affect the curve.

The [enemy HP table](capture-audit/fate-hp.csv) identifies each target by FATE and layout ID. A row marked `unique` has at least two distinct maximum HP values from separate fights. Exactly one integer base HP and curve among the three models below can reproduce all of them. The `observed_max_hp` column lists those values in ascending order. The observations cannot tell us which players earned credit.

All five [Bad Camp supply crates](../data/encounterTimelines/fates/w1f3/398.json) appeared with 488 and 1,773 HP. With 788 base HP, the `bossAdd` curve gives 488 HP at 62% and 1,773 HP at 225%. Glassjaw had 3,971 and 22,978 HP in those fights.

Rows marked `estimated` leave `observed_max_hp` blank. They include targets with only one measured HP value, several possible solutions or uncertain enemy identities. The timelines use comparable enemies and levels to estimate missing values. All twelve Steel Reign entries remain estimates because enemy level also affects HP.

A unique HP result does not determine appearance, attack timing or the mix of enemies. In Sparking Up the Wrong Beach, the table covers the larger group of Cocksure Corsairs with 708 base HP. A smaller group with 633 base HP appeared alongside them. Its spawn locations are unknown, so the timeline still uses one group. The three beach encounters reuse existing models and attack timers for the named enemies. Some targets retain fixed HP based on repeated encounters, including the gates in [Breaching the Hive](../data/encounterTimelines/fates/f1f3/159.json).

When a FATE succeeds, the server counts players who still have positive credit in the territory. Each player counts once. Every wave of the next run of that FATE uses the same count. Behemoth keeps the opening tier when he retreats, so the second phase starts at half of the same maximum HP. The server uses the solo tier on the first run, after a failure or after a clear with no credited players.

- `group` keeps base HP through four contributors. The percentage then grows with the square root of the count up to 16 contributors. From 16 to 40 it grows linearly, reaching 500% at 40.
- `boss` uses 28%, 52%, 76% and 100% for one to four contributors. Each additional contributor adds 12.5 percentage points. The cap at 80 contributors is an estimate.
- `bossAdd` starts at 62%, reaches 100% at four contributors and gains 25 percentage points per contributor up to 40. In [There's Something about Lou](../data/encounterTimelines/fates/f1f1/142.json), the large and medium enemies use `boss` and the small ones use `bossAdd`.

[The server](../src/world/Fate/Fate.cpp) rounds down to a whole percentage first, then to whole HP. With seven contributors, a [Desert Peiste](../data/encounterTimelines/fates/w1f1/349.json) gets 132% of 143 HP, or 188 HP.

## Defeat actions

Each actor's `onDefeat` array accepts one objective action and one optional `bNpcSpawner`. Both run immediately. A spawner can also run alone.

| Action | Effect |
| --- | --- |
| `advanceFate` | Adds `data.amount` points toward the defeat goal and grants contribution to eligible players. |
| `grantFateItem` | Gives eligible players `data.amount` of the collection item, capped by its EventItem stack limit. Hand-ins advance the objective. |
| `failFate` | Fails the event when the actor falls. Use this on an NPC the player must defend. |
| `bNpcSpawner` | Spawns a wave using offsets from the defeated actor. See [There's Something about Lou](../data/encounterTimelines/fates/f1f1/142.json). |

For example, the recruit in [Training Day](../data/encounterTimelines/fates/f1f1/136.json) has `"onDefeat": [{"type": "failFate"}]`. The officer awards one point.

Each spawned entity can trigger its defeat outcome once per run. Separate spawns can share a layout. Starts, defeats, pickups and hand-ins stop at the deadline even between manager updates. During the delivery grace period players can still submit existing items for credit.

```json
{
  "onDefeat": [
    {"type": "advanceFate", "data": {"amount": 1}}
  ]
}
```

When migrating an older version 31 FATE, add `fate.start`, replace `targetLayout` with `trackHpLayout` and an explicit boss action, and replace `protectLayout` with `failFate`. Wrap each existing defeat spawner in an array and include its progress action if appropriate.

Keep actor selection, spawn schedules, objectives, dialogue, timers and rewards in the timeline file. The territory handles registration, participation, timers, payouts and cleanup. Add reusable mechanics to the encounter engine and keep scenario tests separate from the server.

## 3.3 client evidence

Announce the FATE before spawning its actors. On expiry, remove the context immediately. After a successful completion the server keeps the context for five seconds. On a zone transfer, send control 121 for every announced ID, including any still awaiting initialization, before clearing the director and starting the warp. DX11 140D0EB94 updates the current context every frame. Its timer routine at 140D09EE0 writes through the director pointer. Clearing the director while a context remains current can crash the client during Return.

Local IDA input MD5s were `d1250f062d15c36a1449d46b9bacf63b` (DX9) and `719d9a64ab7f9630ad6d4e631383dbd5` (DX11). Addresses are virtual addresses in those databases.

| Operation | DX9 | DX11 |
| --- | --- | --- |
| Actor control dispatch | E53E70 | 140CC9600 |
| Register ID, control 120 | E91980 | 140D0C500 |
| Remove ID, control 121 | E90740 | 140D0AEB0 |
| State, control 116 | E90180 | 140D0A6F0 |
| Progress, control 155 | E8F650 | 140D09B50 |

DX9 E8FFC0 acknowledges loaded data with command 0x32A. E93370 requests context with 0x32C. E8DDA0 requests sync with 0x32D and arguments for ID and enable. The server validates current territory, announcement, range and level. The player and their called companions share participation. Leaving the range drops event enmity and releases a level cap applied by the FATE.

DX9 E93120 sends command 0x329 with the first scene parameter (FATE ID) and entity ID. Sapphire accepts only the live starter within six world units. The registered actor talk check excludes object kind 2 (battle NPC) in both DX9 E91C0D and DX11 140D0C8B4. For these friendly battle NPCs, the server also opens the scene on nearby selection. The graphical prompt and confirmation still need a 3.3 client test.

| Zone IPC | DX9 evidence |
| --- | --- |
| 0x2D2 | F3F060 reads the ID and four bytes of personal work. E8FA60 updates the count at offset 763. E8F060 exposes it as a key item. |
| 0x2D4 | F3F088 reads the ID and entity ID. E90DC0 tracks the last three accessed objects per player. |
| 0x2DA | E8F2D0 reads the ID, reference, radius, height and signed XYZ. All five spatial values are centimeters. The static range uses the invalid actor sentinel. |
| 0x2D5 | E8F280 stores 64-bit start and duration at payload offsets 8 and 16. E8F4B0 sums them. A578A3 subtracts the clock and divides by 60 to display minutes and seconds. |
| 0x2D9 | E903C0 copies 13 work bytes after the ID. The first is progress. When the FATE is current, E8F9A0 updates the duty objective and 83C650 refreshes the UI. Control 155 alone only writes the cached byte at offset 767. |
| 0x2EB | E92180 passes ID, result bit, rank, two summed EXP fields, gil, an optional amount and item pairs to the UI. LogMessage 1258 confirms gil. 9765FB through 976619 register ranks 0, 1 and 2 as gold, silver and bronze. The success bit interpretation and seal display still need a live client check. |

## Coverage and tuning

The local reference capture covers 25 visits to Central Shroud, 476 FATE state observations and 177 actor observations with nonzero FATE IDs. It comes from build `2026.10.16.0000.0000`. Use it for encounter behavior. In particular its active state is 4, while the 3.3 DX9 client tests for 2 at E8FBA0. Keep the 3.3 mapping for packets.

Twenty combat and defense events and two collection events run in rotation. All 47 distinct combinations of FATE ID, base ID, name ID, level, maximum HP and layout ID recorded for those events have matching timeline entries. The 14 pickup layouts also match the capture.

Two more timelines, Sprig Cleaning (122) and Tastes Like Chick (138), are opt-in via `fate.enabled`. Both have records and ranges in the 3.3 data. Neither appeared during the sampled visits. The [community list](https://ffxiv.consolegameswiki.com/wiki/The_Black_Shroud_FATEs) marks them retired without establishing a date. It also supplies provisional maximum rewards.

- Lou Carcolh splits into three medium enemies, each of which splits into three small enemies. Every defeat counts, including the original. The recorded progress matches the integer part of 100 times the number of defeats divided by 13.
- Training Day and The Lindwurm Has Turned begin with a friendly actor. Clever Girls, Spirithold Run and Lady Killer also have supporting actors. In Spite of It All has two additional spriggans that do not count toward the boss objective.
- The observed progress increments support 12 defeats in Lethe on My Mind, 16 in Spirithold Run and 15 in Love Is in the Air. Some events may scale. For example, 12 defeats fit most Clever Girls samples but do not explain a 20% reading.

The offline scheduler allows four non-overlapping events, the median active count observed across visits. It fills one slot every 20 seconds. The first draw prefers events within five levels of a player in the zone. Ordinary events last up to 15 minutes and use five- or eight-minute cooldowns. Both world bosses have 30-minute limits. Steel Reign has a shared one-hour cooldown across all twelve sites. Emptying the zone clears the active encounters. Timers do not persist across server restarts.

Outside the two world boss reward fights, each eligible player in combat and defense events gets one credit per kill if they or an eligible party member were on that enemy's hate list. Success grants 100%, 60% or 30% of base rewards for at least half the objective, at least a quarter or any smaller positive contribution. A player must still be participating at completion. Companions follow the player's effective level throughout the event. Failure grants no completion payout. Normal kill rewards are separate.

The capture does not establish historical HP, all spawn locations, scaling, rotation rules, reward thresholds or exact skill damage. Frost Breath, Aqueous Discharge and Heartstopper use provisional potency 100. Bosses use Sapphire combat AI. Additional abilities, rare drops, special events and cross-zone Steel Reign remain outside this pass.

## Collection events

Check the installed FateEvent widgets when assigning dialogue. Requests use type 5 and ordinary text uses type 0. Most introductions use type 6 for confirmation. That Which Binds Us (180) and Spring Forward, Fall Back (472) reuse plain rows 14 and 146 respectively. For those two, closing the introduction normally starts the event after the server rechecks the encounter, actor and player range.

| FATE | Collector | Sources | Item |
| --- | --- | --- | --- |
| [What's Your Poison](../data/encounterTimelines/fates/f1f1/601.json) | Wood Wailer lance | Six pickups and toadstools | Poisonous Mushroom Spores (2001053) |
| [If I Only Had a Soul](../data/encounterTimelines/fates/f1f1/603.json) | Nameless conjurer | Eight pickups and slate golems | Golem Soulstone (2001056) |

Talk to the collector to start. The offline shortcut `!fate interact` opens the same NPC scene within six world units. Accept level sync if needed. Gather from the ground or defeat the event enemies. For collections with multiple nodes, the last three pickups are unavailable to that player until they use other nodes. Eligible party kills grant one temporary item per eligible player. Only items handed to the collector count toward progress and individual credit. Leaving the territory or ending the FATE clears the temporary inventory.

The capture contains no nonzero hand-in counts. Both events use an estimated target of 12. The 3.3 EventItem rows specify a stack limit of 99. At full progress the [one-minute delivery window](https://ffxiv.consolegameswiki.com/wiki/FATEs) lets players submit remaining items for credit. New spawns and item gains stop. Six deliveries earn full credit with this tuning. Enemy positions near pickup points and one item per kill are estimates.

The DX9 client builds the FATE director in E8E800. Controls 0x72 and 0x73 register and remove actor entries. Controls 0x7D and 0x7E identify the starter and objective. E93CE0 takes the FATE ID and FateEvent row as scene parameters. E929F0 opens the request window for dialogue type 5. E93220 sends item/quantity pairs from container 2005 via a scene yield. E93040 resumes scene 2 on success. The director instance suffix, NPC registration flags and pickup scene need live 3.3 verification.

## Verification

Run `test.cmd` from the XIV Offline checkout. The separate [FATE suite](../tests/xiv_offline/FateSmokeTest.cpp) checks activation, range, kill progress and cleanup in all 16 other zones. It also exercises all 32 Central Shroud timelines, including the interaction starts. Checks cover waiting actors, valid and invalid starter IDs, all 13 Lou defeats, wave limits, objectives, cleanup, cooldowns, the shared Steel Reign timer and rotation. A temporary player exercises registration, sync, boss progress and EXP with currency writes disabled. The collection tests cover NPC scenes, gathering, kill drops, invalid quantities and item IDs, duplicate submissions, moving out of reach, partial deliveries, grace-period credit and a single payout.

[A Mother Scorned](../data/encounterTimelines/fates/f1f1/127.json) uses eight kills across repeated spawn layouts. Check that the objective displays 12%, 25%, 37%, 50%, 62%, 75%, 87% and 100% as each Charging Hog falls. The server sends updated context work with each progress change, including boss HP changes and item deliveries.

For client verification, enter Central Shroud, inspect the map and countdown, then cross an event boundary above the sync ceiling. Accept sync and check companion levels. Defeat an enemy, leave and re-enter the range, and complete the objective. Check the results panel, currency deltas and removal of the marker and level cap.

For Clever Girls (120), verify the first three Anoles near the center, then clear the wave and wait for the next 12-second reinforcement cycle. Use Return with the event active, re-enter Central Shroud and check that only the new rotation appears. On a separate run, remain synced until the timer expires and check that the marker, objective, enemies and level cap disappear together.
