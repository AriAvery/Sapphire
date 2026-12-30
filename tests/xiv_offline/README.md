# XIV Offline integration tests

Run `test.cmd` in the XIV Offline checkout with the game and launcher closed. The script builds the optional `xiv_offline_tests` target, prepares the local database and supplies the same client data and scripts used by the world server. Navigation checks require New Gridania (`f1t1`), Central Shroud (`f1f1`) and Western Thanalan (`w1f1`), including `w1f1.visibility` for the enemy recovery check. If an older cache lacks sight data, run **Options > Build navigation**. To generate only the missing sight file, run `tools\\nav_export.exe "<game>\\sqpack" 2 --visibility w1f1` from `bin`. The runner writes its output to `local/xiv_offline_tests.out` in the launcher checkout.

The executable links the production `world` library. Its [main function](main.cpp) starts the world, calls the suites and shuts it down. It exits with 0 for success, 1 for startup failure or 2 for a failed check.

| File | Coverage |
| --- | --- |
| [BattleSimulation.cpp](BattleSimulation.cpp) | Seeded combat attempts with an equipped Lancer in three solo duties |
| [QuestAudit.cpp](QuestAudit.cpp) | Named client quest rows, script registrations, prerequisites and exercised paths |
| [ActionTests.cpp](ActionTests.cpp) | Hit requirements, exclusive forms, status consumption and revival targets |
| [ConditionTests.cpp](ConditionTests.cpp) | Player conditions and packets |
| [EncounterTests.cpp](EncounterTests.cpp) | Version 31 definitions, dungeon routes, the first eight guildhests, Ifrit helper identities, lethal Hellfire and reset, Titan, target priorities and subactors |
| [RegionalQuestTests.cpp](RegionalQuestTests.cpp) | Quest offers, hunt counts, ambushes, canceled trades and both pairs of Legacy of Allag crystals |
| [FateSmokeTest.cpp](FateSmokeTest.cpp) | Central Shroud timelines, participation and rewards, plus boss, group and wave activation, range, defeat and cleanup in the other 16 ARR field areas |
| [QuestTests.cpp](QuestTests.cpp) | Gridania to Titan script dependencies via each Grand Company, gate retries, field quests, ambush spawn and claim packets for two viewers, leves and solo duties |
| [InventoryTests.cpp](InventoryTests.cpp) | Crystal stacks, Armoury Chest placement, reward capacity, gathering, synthesis, gear repairs and materia persistence |
| [NavigationTests.cpp](NavigationTests.cpp) | Terrain, crowd movement and avoidance |
| [ShopTests.cpp](ShopTests.cpp) | Merchant stock, purchase and sale replies, rejected and partial buybacks, gear restoration and shop exit |
| [PartyTests.cpp](PartyTests.cpp) | Level-20 Ifrit light party simulation, party lifecycle, teleport packets, rapid recall and dismissal cleanup, gear, combat, speed tiers, recasts, periodic damage and healing, movement, player-only EXP and companion level sync |
| [DutyFinderTests.cpp](DutyFinderTests.cpp) | Eight duty unlocks and clears, return locations, registration, companion selection, level sync, wipes and cleanup |

For a client check, use Merchant & Mender shop 262238. Buy item 1824, sell it from the Armoury Chest, buy it back and close the window. Verify the item returns once, the buyback entry disappears, the sale and buyback amounts cancel out and you can move and reopen the shop. The 3.3 captures cover purchases, sales and closing. The five-word buyback request comes from a local session and its response still needs client verification.

Add scenarios to the relevant suite. For a new suite, list its source in [CMakeLists.txt](CMakeLists.txt), declare its entry point in [TestSuites.h](TestSuites.h) and call it from `runTests()`. Return `false` on failure and log enough context to identify the failed scenario. Checks that need the synthetic party's actors can run from `PartyTests.cpp`, as the condition and subactor checks do.

### Scope of the progression checks

The route check resolves quest dependencies from the installed client and looks up
native script handlers. A passing result establishes that the scripts are loaded
and their prerequisites are reachable. Only the interactions exercised by the
individual tests have been simulated.

Encounter tests advance scripted waves and defeat individual actors directly.
They check encounter state and objective selection. Timing, positioning and
damage still require comparison with a period recording.

### Treasure review

Run `python tests/xiv_offline/auditTreasure.py` from the Sapphire root. The read-only
report compares the configured encounter rewards with named chest listings from
FFXIV Info, intersected with equipment names present in the 3.3 client. Each
dungeon's source URL is in [chestReferences.json](chestReferences.json).

The audit exits with a failure if an item is missing or unconfirmed.
The listings mix versions, omit some obsolete items and group repeated encounters.
They cannot establish chest counts, guaranteed rewards, probabilities, HQ rates or
the exact 3.3 contents. The world never reads this fixture.

## Reports

After the world tests pass, look under `bin/log` in the Sapphire build.

- `battle-simulation.csv` records five seeds per scenario. The simulation runs
  the encounter, action execution, recasts, queued effects and quest completion
  with 100 ms clock steps. It places the player at melee distance when switching
  targets. NPCs approach their hate targets in a straight line at run speed.
  The territory player list enables encounter actions as well as basic attacks.
  The report samples net HP changes over task and character updates, including
  regeneration. It distinguishes requested actions from accepted actions.
  The incoming hit probes measure physical and magical damage per 100 before
  block or parry, using the initial enemy before Protect is cast.
  Stage damage measures the first target's HP loss after 30 seconds of attacks
  in the measured stage. For Guardian this is the gargoyle.
  - The isolated Guardian Tree runs start after the scene 6 warp. The level 14
    Lancer in quest gear waits five seconds and alternates True Thrust and
    Vorpal Thrust. The level 18 Archer uses generated equipment and the
    automatic rotation after two seconds.
  - Full runs start at the initial defence and preserve resources across the
    warp. Both classes can target Quzal immediately. Another Lancer run
    clears both waves and requires Blanga to appear. Each of these routes
    must clear five seeds. The tests check Poison, rescue before the gargoyle
    falls, the mage's three spells, Yda's forms and Papalymo's Cure and
    Manaward. The Lancer waits for Protect. The test checks both defence
    ratings and incoming hits, and excludes the hostile target.
  - Rows with `expect_defeat=1` stop attacking after the vanguard. The player
    must die to incoming damage after the reserves appear. A timeout, leaked
    actors, quest advancement or a scene transition fails the test.
  - Target changes and movement are simplified. Use timings to compare
    server builds. Actual player results can vary.
- `quest-coverage.tsv` joins named client quests with native script registration
  and checks that ran for each ID. Interaction, timeline and combat are separate
  observations. An empty check means no coverage recorded. A registered script
  can still have untested steps. Missing prerequisites are listed individually
  without interpreting the quest's prerequisite operator.
