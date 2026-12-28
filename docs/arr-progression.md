# ARR progression from level 35 to 50

The [quest list](arr-progression.csv) follows the 3.3 Quest sheet backward from The Ultimate Weapon, including every prerequisite branch from level 35 onward. It covers 67 main story quests and 53 job quests across ten ARR jobs. The job count includes the later Ninja epilogue gated by Before the Dawn. The rest of the patch story, expansion jobs and optional side quests are outside this audit.

## Changes in play order

| Level | Changes |
|---|---|
| 35 | Restored the first missing offers and routes for eight jobs. Ninja has two quests here. Austerities of Earth still requires the Navel. |
| 36-39 | Checked the Coerthas story offers and the three-way prerequisite for The Best Inventions. |
| 40-43 | Added the second set of job steps including Ninja and Scholar battles. Checked the Stone Vigil quest gate. |
| 44 | Connected the solo battle in Notorious Biggs. Kept the Howling Eye gate and its subsequent Summoner prerequisite. |
| 45 | All ten job quests award original armor at the relevant caches, trials, handoffs or rituals. Alberic gives the Drachen Armet at turn-in. Higher-level sets keep their original quest rewards, including the separate Black Mage and Ninja quests. |
| 46 | Replaced automatic progress with solo battles in Fool Me Twice, Every Little Thing She Does Is Magitek and Escape from Castrum Centri. |
| 49-50 | Added Cape Westwind, Castrum Meridianum and the Praetorium to [duty progression](duties.md). Added the remaining level 50 job scripts and encounters. |

## Reading the evidence

The original gaps were 43 missing job scripts, 16 associated job battles, four story battles that could be skipped, and three story duty routes. Black Mage and White Mage already had scripts. The new job scripts use the existing QuestRoute system, and the prerequisites and action rewards come from the client sheets.

The audit matched all 306 referenced scenes in the 43 new scripts to client scene IDs. Each client journal sequence has a corresponding route step. All 40 job actions reference distinct unlock flags. These checks cover data consistency. A matching scene ID alone cannot confirm the scene order or gameplay.

The offline suite checks every listed offer at its giver, missing prerequisites, minimum level and map visibility. It also checks the new job offers with the wrong class, declines and acceptance. The interaction column records the separate interaction coverage flag from the server audit. The audit recorded interaction coverage on 26 of the 120 quests. A blank means the suite did not record that flag. Individual checks can cover part of a quest. The tests exercise the Warrior and Dragoon level 35 field encounters through action unlock, and the two short Ninja hand-ins. The timeline column covers all 26 solo battles in this range. It records scripted battle checks, including defeat, retry and quest sequence changes. These tests can force enemy deaths.

## Live checks still needed

1. Play the field objectives in order from level 35. Check range prompts, enemy ownership, targeted actions, journal counts, and resuming after leaving the zone. Confirm the next offer appears after each turn-in.
2. Check level 45 pickups with a partly full armory. A full inventory should leave the objective available to retry. Turn-in recovers any missing original pieces for quests already in progress.
3. Check solo combat balance, actors, scene order and camera transitions. The new encounters use simplified waves. Some Ninja NPC metadata and positions are approximations. The Dragoon fight uses attackable dragon-power enemies before Estinien.
4. Play the three final duties with companions. Verify floor transfers, wipe recovery and the arrival scenes after exit. The reduced routes omit much of the original traversal and mechanics.

To refresh results, run the offline suite and compare its log/quest-coverage.tsv with the CSV. Quest IDs in the CSV are full event IDs. Duty steps are drawn from data/dutyQuests.json. Step 255 means ready for turn-in.
