# Encounter definitions for the 3.3 server

The instance creates its event objects, then registers an `EncounterDefinition::load` path relative to `data/encounterTimelines`, without the JSON extension. The instance decides when to initialize each encounter and ticks it through `Encounter::update`. The Bowl of Embers uses a single controller encounter. Sastasha registers four fights and a territory timeline called Reef. The director reports events and advances objectives. Timelines own encounter spawns, attacks, animation and retreat. Reconfigure CMake after changing data to refresh the runtime copy.

## Duty music

The director starts with the duty's `InstanceContent.Music` value. The 3.3 entry scene takes seven arguments, with the current music ID first and option flags last. Rejoining adds the remaining time as an eighth argument. Keep the third argument at `14400`, as observed in the 3.3 captures.

An override of zero lets the client use the territory music. Sastasha starts this way. The Bowl of Embers supplies track 120 and the Navel supplies 157. The Navel's territory alone resolves to silence, so test the entry music after skipping the cutscene as well as during combat. Rejoining after a music change should use the current override.

## Version 31

The examples in [Sastasha](../data/encounterTimelines/dungeons/sastasha) and [Ifrit Normal](../data/encounterTimelines/trials/IfritNormal.json) are the reference files for this fork's interpretation of the supplied version 31 example. The version 30 timeline reader remains available for scripts with C++ definitions.

| Field | Contract |
| --- | --- |
| `key`, `name` | Stable instance lookup key and display name |
| `arena` | `polygon` with a file under `data/encounterShapes`, `cylinder` with center, radius and height, or `box` with min and max. Points are XYZ triples. |
| `actors` | BNpcs have a unique name, layout ID, HP (positive, or zero to keep the layout default in an ambient timeline), flags and a definition binding. Initial actors spawn at encounter initialization. Timeline actors spawn through a timepoint or a mechanic calling `spawnParticipant`. |
| `completion` | `allRequiredDefeated` waits for every required initial actor. `retreatBelowPercent` also accepts a living required actor below the specified percent. Supporting actors never block completion. |
| `eobjs` | Each alias binds to an existing instance object by name. Lockout entrance and exit lists use those aliases. A reset preserves object identity. |
| `lockout`, `placeName`, `bgm` | Sealing uses `enabled` and `delayMs`. The place name drives announcements. Music uses `combat` and `restore`. |
| `lifecycle` | `onReset` establishes the initial state and runs again on reset. `onActivate` runs on combat activation. `onSuccess` runs after unlocking. Steps execute in declaration order. Supported immediate steps are `setEObjTimeline` with a target and mask, and `setEObjState` with a target and state. Use phase schedules for delayed steps. |
| `phases`, `triggers`, `selectors`, `mechanics` | Existing controller timeline syntax. Actor-level triggers are included in every phase. Trigger IDs must be unique within the resulting phase. Empty phase lists are valid for passive participants. |

## Encounter objectives and action phases

A version 31 wave can specify a positive deadlineMs. The encounter fails if the blocking actors are alive at the deadline. The protectors list determines which actors block progress and shield the source. Without protectors, all actors in that wave block the next wave. A template with baseId and nameId can use spawnAtSource to create a target on the source's current position.

A single-actor wave can specify captiveStatus to restrain an eligible player other than the main enmity target. The wave spawns at the player's position and removes only its own effect on defeat or reset. A solo player can still defeat the object.

Actions accept inclusive `hpMin` and `hpMax` limits. Set `once` for one cast per spawn. Wave numbers start at one. Use `afterWave` to enable a rule when that wave ends and `untilWave` to retire it at that point. Separate rules give each phase its own initial delay and cooldown.

On a cylindrical arena, `arenaRadius` on a one-time action sets the supported floor radius for companions when the cast finishes. Companions plan against the new radius while the old floor is still safe. Player falls use reported height below the deck. The radius resets on a wipe. See [Titan](../data/encounterTimelines/dungeons/navel/Titan.json).

A wave with `spawnAtSource`, `protectors` and `exposePart` keeps the boss stationary and untargetable while it continues attacking. The party targets the exposed part. Setting both `takeoffAction` and `landingAction` on a shield wave makes the boss jump for `staggerMs` when the shield breaks, then land at the center without shrinking the arena. Without the jump actions the boss remains vulnerable during the stagger.

Each exposed part must match a slot in the boss's `BNpcParts` row. For normal Titan, base 246 refers to row 3. Slot 0 identifies base 1507 and the `atr_parts_heart` attribute on model m0098b0001. The target keeps its own HP. The client attaches it to the animated chest while the server uses the scaled horizontal offset (2.25 yalms forward) for combat.

Without `protectors`, `exposePart` attaches all actors in the wave and preserves the body's default appearance, movement and targetability. [Graffias](../data/encounterTimelines/dungeons/totorak/Graffias.json) (base 259) uses row 1, slot 0 for its tail (base 266). Model m0001b0003 shows `atr_parts_tail` by default. At 56% HP the tail becomes a separate target and follows Graffias with zero horizontal offset. Breaking it hides the tail for the rest of the pull.

The [Temple Guardian](../data/encounterTimelines/dungeons/theSunkenTempleofQarn/TempleGuardian.json) uses `regeneratePart` for one repeating shield wave. Its Soulstone exists before the pull. The body stays mobile and selectable while shielded. Base 1755 refers to row 6, slot 0, base 2042 and `atr_parts_breast` on m0021b0001. The scaled offset is one yalm forward. When the part breaks, the Guardian can die during the stagger. A surviving Guardian restores the same slot with a fresh actor and full part HP.

The 3.3 Create payload uses object subtype 1 and the parent's entity ID for a targetable part. Byte 0x27F holds the slot index on the child and starts four model state bytes on the parent. Actor control 0x1E updates the parent as the part becomes visible (1) or breaks (2). The break includes the child ID for the effect and battle log. A fresh Titan starts at the model default (0).

## Navigation and cover

Build navigation in the launcher to add missing `.visibility` files to existing maps. The launcher retains valid walking meshes and their receipts. For a single map, run `nav_export "<game>/sqpack" 2 --visibility s1d1` from a staging directory and copy the resulting `navi/s1d1/s1d1.visibility` alongside the matching `.nav` file. A full export writes both walking and sight data. Re-export both when the underlying geometry changes.

Each territory owns its crowd, tile cache and active barriers. `setBarrier(closed)` synchronizes collision and the object's hide mask. Use `setState` separately for an animated door. A destructible barrier can specify its damageable actor with `setBarrier(true, actorId)`. Only shots targeting that actor ignore its own collider. Box dimensions are half extents. Vector rotations describe bound-group coordinates and scalar rotations describe legacy world coordinates.

Lifecycle and timeline `setEObjState` steps accept an optional `surface` alongside `collision`.

| Surface | Movement | Sight |
| --- | --- | --- |
| `door`, `obstacle`, `arenaSeal` | Blocked | Blocked |
| `movementOnly` | Blocked | Clear |
| `sightOnly` | Walkable | Blocked |
| `slow`, `hazard` | Route cost 1.5 or 8 | Clear |

Route costs influence path choice. Apply gameplay effects such as Leaden separately. Keep cost and sight-only volumes clear of blocking volumes. Detour stores one area per cell, so an overlapping volume can replace the movement flags of a closed door. Sight checks evaluate each active volume independently. Scripted `pathTo` defaults to respecting barriers. Use `ignoreObstacles` only for paths explicitly allowed to cross them. Retreating enemies restore normal filtering when they return home.

Targeted actions check sight at cast start and resolution. A party response of `cover` also applies visibility per victim when resolving an area attack. The sight test checks active volumes immediately and traces between points 1.2 yalms above each actor's feet. Maps without sight data fall back to a navigation ray when both endpoints are on the mesh. Use the `get los` debug command with an actor targeted to compare facing, sight, navigation ray, walking route and tile revision.

## Arena shapes

In Toolkit's Zone Editor, pick a floor anchor and select collision boxes across each entrance and exit. Generate the region, inspect the barrier edges and test markers on both sides. Use the Y gate for stacked rooms. Enable **Preserve navmesh gaps and floors** for concave rooms, holes and multiple floor heights. The editor exports to `tools/arena_bounds/<territory>`. Copy the reviewed JSON to `data/encounterShapes` and reference its relative path without the extension in `arena.file`.

The runtime accepts the existing `anchor`, `clippedHull2D` and `yRange` fields. A ring may contain concave edges and an optional `holes` array of excluded rings. When `regions` is present and nonempty, its entries each provide their own `clippedHull2D`, `yRange` and optional holes. Their union defines membership. Polygon references are diagnostic and can change on a tile rebuild. Check the anchor, every participant spawn, the entrance threshold and the floor above and below before enabling a new shape.

## Copperbell Mines

Regenerate `w1d1` with the current `nav_export` if companions drop below the metal grates between Kottos and the second lift. The grates use model collision boxes. An older OBJ contains the rails but omits the deck. Export the zone again from the client and install the matching `.nav`, `.navmesh_cache` and `.ground` files together. A fresh duty instance loads the updated routes.

The Copperbell route test walks a companion along the grates past the two Errant Soul spawns to the upper lift landing. It checks floor height along the route and tests enemy pathfinding in both directions.

The [walkthrough](https://www.youtube.com/watch?v=hK1rXlflsdM) shows the first lift at 1:04, Kottos's waves at 4:34, a quencher attacking the cap at 10:17 and Gyges moving to the wall at 13:23. The 3.3 packet captures cover the approach. Fourteen public FF Logs reports from November 2016 through November 2021 cover the pre-rework encounters. Eight include cast starts. Use the [November 9](https://www.fflogs.com/reports/ajym7TdtYpRKPg8X#fight=8) and [November 10](https://www.fflogs.com/reports/wQR8y24DmhndbGxZ#fight=45) 2016 runs for early HP values. Later runs show lower HP for ordinary enemies (1,051 instead of 1,239) and the two optional giants (2,103 instead of 2,479). The entry captures confirm 1,239.

* [Kottos](https://www.fflogs.com/reports/wQR8y24DmhndbGxZ#fight=45) has 2,214 HP. Each cast-bearing run shows 25 sifters (110 HP) and three Flambeaux (276 HP). The pack boundaries and Flambeau fuse are estimates. Kottos uses the instant Grand Slam (989) and casts Immortalize (694) for 2.5 seconds. The 75% trigger and mitigation strength are approximate.
* [Ichorous Ire](https://www.fflogs.com/reports/wQR8y24DmhndbGxZ#fight=48) has 184,500 HP. The two large and four medium pieces have 147,600 and 110,700 HP each. The eight vulnerable pieces and quenchers have 110 HP each. Only the device caps have 738 HP. Allow about 12.5 seconds for the chase plus a three-second Self-destruct cast.
* [Gyges](https://www.fflogs.com/reports/wQR8y24DmhndbGxZ#fight=50) has 11,955 HP and servants have 738 HP. Grand Slam gives way to four-second Colossal Slams around 60% HP. Smite of Rage grants Boost around 40%. The [east boulder](https://www.fflogs.com/reports/KH4PC7ThFyGx1jYc#fight=43) has 182 HP, the west 840. The server models the typical east break with two swings and a Grand Slam. Servants share damage on the west wall, opening with Grand Slam and swinging about every three seconds.
* Route skill timers approximate the first observed event and subsequent intervals. Spriggan Copper Coppers use Frenetic Flurry and Haste, while carriers use Romp and Jittering Jig. Haste shortens the swing interval from 3 to about 2.1 seconds. Potencies, buff strengths other than Haste, and timings without repeated casts remain estimates.

* `route.json` pairs each lift platform with two landings. Each landing needs a gate, a call switch, a cabin lever and a center for boarding and height correction. Only the first descent advances the route.
* Copperbell's 3.3 duty display uses director byte 0 for cumulative milestones (1, 3, 7), byte 1 for tiny keys (2000441) and byte 2 for firesand (2000442). Loading a chamber spends both pinches.
* Keep the Flambeau spawn on the connected arena floor. The old point (41, -10, -86) sits on an isolated part of the navigation mesh. The three repositioned wave actors use `NoDeaggro` so they cannot retreat to their original layout positions during combat. The encounter still handles wipes.
* Kottos uses `reuseDefeated` to replace cleared packs without duplicating live actors. Flambeaux use `selfDestruct` on action 337. Finishing the cast kills the caster before the wave checks for surviving enemies.
* In Ire's device waves the first actor carries `DeviceCharge`. The remaining actors pursue it and companions prioritize the quenchers. The fuse starts the Self-destruct cast. An interruption postpones the blast.
* Each device stage specifies a `fragments` layout and count per parent. The first stage replaces the original source. Each subsequent stage replaces pieces created by the previous stage. A blast checks the size and position of each surviving parent independently. Only the final pieces take normal damage.
* The last blast opens the route to Gyges. The Stonebreaker (4023560) can be bypassed, so it starts alongside Gyges as an optional encounter. Requiring its death leaves the arena entrance sealed for parties that walk past it.
* `Dungeon::updateGyges` manages the two breakable walls. The actor must get within striking distance. The two servant layouts can be reused after death. A wipe restores collision, removes the supporting actors and resets both walls.
* Use `PreserveCombat` on both the initial wall approach and its fallback path. Normal combat exit clears enmity, which causes the encounter to reset when Gyges starts moving at 80% HP. The regression test runs the combat AI before that move, seals the arena at 15 seconds and checks that Gyges returns to his previous target.

## Territory timelines and waves

Use `arena.type: "territory"` with `completion.type: "ambient"`, no required actors and disabled lockout for a timeline that runs throughout a duty. A boss wipe preserves territory progress. In [Reef.json](../data/encounterTimelines/dungeons/sastasha/Reef.json), the instance calls `notifyEvent` when a player interacts with a coral or door. A dormant actor can specify `binding.spawnEvent`, `binding.despawnEvent` and `binding.targetInstigator`. The first ready `ambientActions` rule for a BNpc name ID and HP band controls its action. An optional `baseId` on an action limits it to that BNpc base. For example, Toto-Rak uses name 441 for both Warden's Whips, but only base 1355 uses the roaming Acid Mist opener.

A territory timeline can also set `combatProfiles` for existing enemies and later spawns. Each entry has a `nameId`, an `autoAttackId` (use `null` to suppress weapon swings), and an optional `range` in yalms. The combat controller adds both hitbox radii to this distance. Keep the stopping distance within the reach of the skills in the rotation. Actors without a profile keep the default swing and three-yalm reach. The most specific profile wins. Match `nameId` with `baseId` and `layoutId` first, then name and base, then name alone. An entry with `layoutId` requires `baseId`. Each combination must be unique.

In a retreat encounter, set `binding.remainOnSuccess` on a supporting actor that should keep fighting after the boss leaves. Success releases the actor into the territory with its existing enmity. A wipe before retreat still cleans up the actor. Put skills that should continue after release in the territory timeline.

The Sastasha [Chopper casts](https://www.youtube.com/watch?v=UKt8rJMzlpA&t=436s) are about twelve seconds apart. [Madison's hounds](https://www.youtube.com/watch?v=UKt8rJMzlpA&t=806s) continue fighting past his retreat. The recording and the supplied combat capture are from later versions. The 3.3 Action sheet provides the targeting, cast times and recasts. The schedules, the Shalloweye's low-health trigger and the preferred ranged distance are estimates. Weapon attacks 870 through 873 retain the previous base swing potency.

### The Tam-Tara Deepcroft

The supplied 3.35 run in territory 164 contains 136 enemy Create packets (0x190) for 74 distinct actors. Count each actor once even when it leaves and re-enters view. The following values come from max HP on creation and 68 kill awards in GainExpMsg (0x143, control 7). The server estimates base EXP by dividing each award by its bonus multiplier and rounding to the nearest integer. Apply local rates only after that step.

| Enemy | HP | Kills | Recorded EXP per kill | Estimated base EXP |
| --- | ---: | ---: | ---: | ---: |
| Roaming enemies and rosary guards | 1,155 | 41 | 1,041 (+170%) | 386 |
| Gravediggers | 577 | 9 | 1,041 (+170%) | 386 |
| Priests, Octavel and imps | 516 | 7 | 166 (+170%) | 61 |
| Summoned skeletons and mitelings | 172 | 7 | 166 (+170%) | 61 |
| Void Soulcounters | 4,128 | 3 | 2,080 (+170%) | 770 |
| Galvanth | 6,329 | 1 | 5,449 (+135%) | 2,319 |

The separate 3,500 EXP award has no enemy source. Five croftlights and one roaming miteling survived. [FF Logs, fight 1](https://www.fflogs.com/reports/QkK7p1Vcy8ZLHRGv#fight=1) confirms Thunder (968) for croftlights. Their rewards remain inferred. Roaming and summoned mitelings share name ID 111, so use base IDs 1350 and 127 to distinguish them. In [Deepcroft.json](../data/encounterTimelines/dungeons/tamtara/Deepcroft.json), `roamingHp` only applies to ambient spawns. Scripted actors set their own HP.

The first ritual unlocks the shortcut. Using its orb then removes the exit wall. The two final orbs each produce a Director update (0x226). The entry walls begin hidden with permission mask 7, become solid during lockout and reopen on victory or reset. The [route](../data/encounterTimelines/dungeons/tamtara/route.json) keeps interaction checks active while objectives are visible.

The purple entrance lines have their own CreateObject (0x19D) directions. Layouts 4108066, 4108073 and 4108099 use packed directions 18067, 39808 and 25922 respectively. The sealed barrier uses 54645. Each orb and the barrier starts event action 24. Cancelling leaves the object available and completing it rechecks the player's distance and the current objective.

For Condemnation (912), each recorded RequestCast (0x196) heading matches the packed direction in ActionResult (0x147). The main target remains the Soulcounter even when the target count is zero. To check this in the client, move behind the caster during the wind-up and compare the animation with the original cone.

The [Galvanth timeline](../data/encounterTimelines/dungeons/tamtara/Galvanth.json) approximates wave thresholds from the nearest HP updates. Imps channel to the current boss actor. Drain Touch heals a quarter of damage dealt, rounded down. Cast durations follow 0x196. Damage potencies are estimates. Mind Blast missed the party in the packet recording.

Ten public FF Logs runs from 2018 through 2021 corroborate the boss and add HP where resources were recorded. The later reports show 980 for roaming enemies and rosary guards and 490 for gravediggers. Keep the 3.35 spawn values above for this build. Exclude the two near-instant Galvanth clears from timing estimates. Six runs recorded cast starts. Use the first observed combat event for each enemy as the time origin and measure successive starts, so movement, interrupts and other casts can shift these estimates.

* In [the rituals](https://www.fflogs.com/reports/QkK7p1Vcy8ZLHRGv#fight=2), 17 Soulcounters with cast data put Enthunder at about 0.8 s, Dark Orb at 10.4 s and Condemnation at 22.1 s. The median second Dark Orb was at 19.2 s. None of the 17 used a third, even in fights lasting over 35 s. Schedule the pair once per estimated 33 s Enthunder cycle to avoid an extra Orb immediately after Condemnation. No second Condemnation was recorded, so its 24 s repeat remains an estimate.
* [Galvanth](https://www.fflogs.com/reports/Mtgh1TcGZ2HLJrWX#fight=10) starts Water about every 3.2 s. Drain Touch starts around 80% HP and repeats about every 26 s. Mind Blast starts at 47.1 to 49.3% HP with a five-second cast. The one [observed repeat](https://www.fflogs.com/reports/3jx6Xg4yBFZLbJ9C#fight=7) came 61.53 s after the first start. The one-second delay below half HP is approximate.
* Fire, Blizzard and Thunder repeat in roughly 3.1 to 3.2 s. Melee specials vary more with approach distance. The ambient schedule uses rounded median delays and repeats, including an early Hell Slash for summoned skeletons.

Each rule accepts either an `actionId` or a repeating `rotation` of action IDs.
For example, the following rule starts a three-step melee rotation.

```json
{"nameId": 619, "rotation": [53, 54, 56], "initialDelayMs": 0, "cooldownMs": 2500, "range": 4}
```

The delay starts on the first eligible combat update. Without an explicit delay,
one-shot rules start immediately and repeating rules wait half their cooldown.
A rotation cannot be marked `once`. Each spawn tracks its own step and next
eligible time per rule. Only an accepted action advances the rotation.
The interval is at least the action sheet recast. The normal action manager
handles costs, casts, interrupts and effects.

An infinite schedule can set `loopIntervalMs` to repeat on a fixed clock. Timepoints use offsets within the interval. A late tick skips missed cycles. Each Sastasha clam opens for seven seconds and closes for four. It stays closed after death.

The 3.3 shell asset assigns timeline members 7, 8, 5, 4 and 6 to the first five `SGSettings` slots. Mask 21 opens the shell, starts the glow and plays the spawn pulse. Mask 10 closes the shell and stops the glow. The hidden door after Chopper uses the shared group's door state (3 closed, 2 open) alongside server collision.

Each clam uses a single spawner with four position offsets and no subactors. This timepoint releases up to two seekers on opening.

```json
{
  "type": "bNpcSpawner",
  "startTime": 2000,
  "data": {
    "spawnActor": "Seeker1",
    "count": 2,
    "maxCount": 4,
    "offsets": [[-0.6, 0, 0], [0.6, 0, 0], [-0.6, 0, 1], [0.6, 0, 1]]
  }
}
```

The owner is the scheduled BNpc. The spawn template is a supporting actor with timeline activation and empty phase and subactor lists. Each live child occupies one slot for that owner and template. Optional emitters name one subactor per spawn in the wave. Optional XYZ offsets specify one position per slot relative to the template spawn point, rotated by the owner. Children inherit the owner's current target and fight as independent BNpcs. Use `bNpcSpawn` with an optional `hateSource` for a single named participant.

## Solo quest battles

The instance script selects a [quest battle timeline](../data/encounterTimelines/questbattles)
with `QuestBattle::setTimeline` during initialization. The quest battle director
starts it once the player is ready. The territory ticks it alongside other
encounters. Player defeat or expiry of the QuestBattle sheet time limit fails
the duty. The quest advances through its completion callback after the final scene.
The initiating quest supplies the quest ID because the client battle row can
reference another event handler. Pass zero as the second argument to
`setTimeline` for battles without an opening scene. Initialization rejects
scripts with no timeline before registering an instance or transferring a player.

Keep spawns, HP, targeting and phase changes in the version 31 definition.
The encounter applies each actor's HP after the BNpc calculates its base stats.
For targeted `castAction` timepoints, `fallbackPotency` supplies damage only
when the action table has no usable effects. Spirithold Broken uses this for
True Grit and Plaincracker.

Use a territory timeline with ambient completion and a `director` phase list.
The `allDefeated` trigger takes an array of BNpc names in `paramData.actors`.
Every named participant must have spawned and died. Trigger IDs set priority
within a phase, so the protection failure in Leia's Legacy precedes victory.

A quest battle can opt into `dutySupport` at the root of its definition.
Each of `tank`, `healer` and `damage` is optional and supplies a `statusId`.
The optional `damageDealt` and `damageTaken` fields are percentage changes.
For example, `-30` for damage taken retains 70% of the mitigated hit.
`missingHpRegen` restores a percentage of missing HP on the normal player tick.
The director removes only its own effect on completion, failure or departure.
The `playerHasStatus` trigger reads `paramData.statusId` on the duty participant.
See [To Guard a Guardian](../data/encounterTimelines/questbattles/ToGuardaGuardian.json).

### Battle dialogue

Use a `battleTalk` timepoint with a director and a named speaker in the
timeline. The speaker must have spawned when the line fires. For a line
without a speaker, set `talkerActorName` to an empty string. The handler
on the client resolves the row against the current director.

```json
{
  "type": "battleTalk",
  "startTime": 2000,
  "data": {
    "battleTalkId": 173, "kind": 2, "length": 3500,
    "nameId": 617, "talkerActorName": "Mage", "params": []
  }
}
```

Omit `params` or pass an empty list for zero arguments. A single zero in
the list counts as one argument. The 3.3 client reads the count at IPC
offset 0x30 and the values from 0x34. Use up to eight 32-bit values.
The packet wrapper selects the smallest supported capacity of 2, 4 or 8.

### Quest battle objectives

Use the `PassiveObject` flag for destructible scenery such as the two boulders in [The Lominsan Way](../data/encounterTimelines/questbattles/TheLominsanWay.json). Leave the object's name out of the wave's `engage` mapping. The object takes damage and retains kill credit without acquiring a target, moving, turning or attacking. Scripted effects such as a pod's proximity fuse can still run. Use `Immobile` alone for stationary enemies that should turn and fight.

The `QuestBattleObjectives` mechanic provides four operations.

- `wave` emits a spawn event, then assigns each actor in `engage` a list of opponents in priority order. The reserved target `player` refers to the duty participant.
- `heal` casts the configured action on the friendly target with the lowest HP percentage below the threshold and within 30 yalms. Set `requireSafeCaster` to skip a cast if a living enemy has the caster at the top of its hate list.
- `intermission` removes the current participants, plays a scene and sets the specified director sequence on scene return. A `directorSeqEquals` trigger can then start the next phase.
- `finish` ends the duty with a closing scene or signals failure with `failed`. Use `requireAlive` with an actor name to check a protection objective on the victory tick. Both outcomes clear combatants and pending casts.

### Balance and verification

The [quest tests](../tests/xiv_offline/QuestTests.cpp) check the nine playable
timelines. They compare spawned HP to each definition, sample enemy attacks
against an unarmoured character at quest level, and drive the encounter through
failure and completion. Check movement, sustained damage and actual clear times
in the client as well.

HP references are community observations matched by BNpc base ID. See
[Beastkin](https://finalfantasy.fandom.com/wiki/Final_Fantasy_XIV_enemies/Beastkin)
for the Grotto, [Spoken](https://finalfantasy.fandom.com/wiki/Final_Fantasy_XIV_enemies/Spoken)
for the Ixal and Amalj'aa, and [Disciples of Magic](https://finalfantasy.fandom.com/wiki/Final_Fantasy_XIV_enemies/Disciples_of_Magic)
for the masked mage and hedge knight conjurer. The client supplies levels,
sync caps and cast times. Exact patch 3.3 HP, potency and timings remain
unverified. In particular, the final wave of Lord of the Inferno uses a
60-second survival window or an earlier clear of the escort. The
[quest guide](https://www.thonky.com/final-fantasy-xiv/quests/lord-of-the-inferno)
indicates that Highcant can be ignored.

## Action targets

Scheduled actions default to `"target": "highestEnmity"`. Use `"target": "randomPlayer"` to aim at one living player on the caster's hate list within the action range and instance. This includes virtual party members. The selection applies to one cast and preserves the hate order. Self casts use `"targetSelf": true` alone. Combining that option with an explicit target fails validation.

[Titan's Landslide](https://ffxiv.guide/arr/titan) and [Aiatar's ranged poison](https://forum.square-enix.com/ffxiv/threads/76821) use this selection. The target rule alone does not implement a persistent poison pool or healing in that pool.

## Object phases and encounter rules

Bound objects accept initial phases, triggers, schedules and entry or exit actions. `setEObjTimeline` can replace the animation with `mask`, or clear and set selected bits. A nonzero `ifAnyMask` requires at least one matching bit. Steps run in order and leave interaction state, visibility and collision alone.

```json
{
  "type": "setEObjTimeline",
  "data": { "target": "NorthwestGrate", "ifAnyMask": 4, "clearMask": 4, "setMask": 8 }
}
```

[Denn.json](../data/encounterTimelines/dungeons/sastasha/Denn.json) uses `startHpPercent` on one-shot schedules. The clock starts when the source reaches the threshold and can act. When a schedule in a `finishGroup` starts, it replaces the previous deadline for that group. Grates still bubbling share the new 16-second window. An interrupted grate stays closed until that wave ends. A later threshold can open it again. `transitionObjects` changes the phase of each named target, optionally filtering by `ifPhase` and announcing the number changed with `countMessage`. This lets an interaction interrupt one grate independently. `linkParticipants` lets targetable encounter members assist each other. A single-boss retreat can specify `completion.retreatPhase` and `durationMs` for the final movement and delayed removal.

## Subactors

Declare children in order, for example `"subactors": [{"name": "North"}, {"name": "South"}]`. Use the child's name in a cast's `sourceActor`, a position step's `actorName` or an interrupt. A subactor belongs to its BNpc and shares the parent's layout. It has a transform and one independent cast. It shares the parent's territory entry, AI controller, navigation agent, hate list and HP. A targetable add such as the Infernal Nail needs a BNpc definition.

Each viewer receives the parent spawn followed immediately by the declared children. By default the viewer allocator uses the parent ID and a one-based ordinal internally. The packets carry individual display slots, the invalid entity sentinel for each child and a parent reference. If the viewer has insufficient free slots, the group is skipped as a unit. Removal frees the children before the parent. Reset, death and zone removal interrupt pending casts.

For Ifrit Normal layout 4126284, each child gets a distinct actor ID from the territory and a zero parent field, matching the twenty helper creates in the 3.3 entry recording. Display slots use those IDs directly. Casts, effects and interruptions identify the casting child. Combat calculations still use the owner. Other subactors use their parent as the packet source. Position steps update the child transform. Ground positions and cast rotations are captured per action, so parallel casts leave the parent's transform, current cast and navigation agent intact.

## Client evidence and limitations

Both IDA input hashes were checked against the local 3.3 executables. Addresses are virtual addresses in those databases.

| Client | Creation and pending queue | Deletion | Character lookup |
| --- | --- | --- | --- |
| DX9, MD5 `d1250f062d15c36a1449d46b9bacf63b` | `0xE53970`, `0xE53590` | `0xE52F90` | `0xE4A220` |
| DX11, MD5 `719d9a64ab7f9630ad6d4e631383dbd5` | `0x140CC8F00`, `0x140CC8990` | `0x140CC8250` | `0x140CBDA20` |

Both clients take the display slot from byte 45 of the create payload, deduplicate pending creates by slot, and use byte zero of the delete payload to clear the queued and displayed slot. Both character lookup routines scan up to 100 slots and return the first match on the entity field at offset 0x74. The DX9 cast handler at `0xE50BB0` and result handlers at `0xE4B170` and `0xE4B1A0` resolve by entity ID. A shared invalid ID cannot distinguish simultaneous casts in that lookup. Parent attribution is a compatibility choice. Static inspection does not establish retail's exact wire representation, object subtype or simultaneous visual effects.

## Verification

Run `test.cmd` from the XIV Offline checkout. The [test runner](../tests/xiv_offline) exercises the [Gridania solo duties](gridania-quests.md#solo-duties), rejects a duplicate child name, starts real Sastasha and Ifrit instances and checks clam timing and capacity, crew assists, retreats, object masks, grate interruptions, deferred spawns, reset, parent identity, concurrent outer plumes and cleanup. For a live client check, observe the outer plumes from two entry times, then wipe during a cast and re-enter. Check each ground effect against its hit area, look for duplicate models or stale effects, and confirm the Nail remains independently targetable.

## Companion responses

Version 31 action entries can add an optional `party` object. Use it only
when the mechanic and its targeting have been verified.

| Object | Response during the cast |
| --- | --- |
| `{"response":"stack","radius":5}` | Move inside the marked member's radius |
| `{"response":"spread","radius":5}` | Move outside the marked member's radius |
| `{"response":"cover"}` | Seek a walkable point out of sight of the caster |

Stack and spread need a non-self target and a positive radius up to 50.
The marked member remains free to dodge. Cover uses the navigation provider's
line of sight as an approximation. These instructions affect positioning only.
The timeline or action must already resolve the corresponding effect. Ordinary
area attacks still use action geometry. No stack, spread or cover calls are
assigned to live encounters by default.

An announced arena collapse constrains movement before damage begins. Captive
companions cannot act. When a device wave is ready, one available damage dealer
approaches the object and attempts the same activation as a player within three
yalms and line of sight. A player can activate it first. No dungeon IDs or
object names are needed in party logic.
