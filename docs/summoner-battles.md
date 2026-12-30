# Summoner solo duties

The references below are public FF Logs fights. Match NPCs by territory and BNpcBase, then use the local 3.3 Level, Quest, QuestBattle, Status and Action rows for layout IDs, objectives and action compatibility. Report actor IDs are local to an upload. Multiple fights can cover one duty attempt and several uploads have identical timestamps.

| Duty | Quest | Territory | Evidence and behavior |
| --- | --- | --- | --- |
| 79 - Austerities of Flame | 66627 | 323 | [Fight 27](https://www.fflogs.com/reports/7dpMmacQ3DW4tgRr#fight=27) shows Ifrit-Egi active through the reinforcements. The shivers and nails join the fight in two waves. |
| 80 - Austerities of Earth | 66628 | 324 | [Fight 26](https://www.fflogs.com/reports/4MhYXnR8xNtjfH3G#fight=26) shows Titan-Egi, then Tristan with Ifrit-Egi. Stop precedes Gravity Force. |
| 81 - Austerities of Wind | 66631 | 325 | [Fights 17](https://www.fflogs.com/reports/f7VrCpXmRn9wYGWh#fight=17) and [18](https://www.fflogs.com/reports/f7VrCpXmRn9wYGWh#fight=18) cover Garuda-Egi, feathers and two sisters. The feathers use action 665. |
| 82 - Primal Burdens | 66632 | 326 | [Fight 84](https://www.fflogs.com/reports/h8qP7214rQvBWDNK#fight=84) provides older HP and damage. [Fight 21](https://www.fflogs.com/reports/f7VrCpXmRn9wYGWh#fight=21) shows Last Supper (1348) targeting Belias and healing Tristan. Armageddon follows the sacrifice. |
| 149 - I Could Have Tranced All Night | 67640 | 502 | [Fight 55](https://www.fflogs.com/reports/gm4BX6h2f3JqFt8P#fight=55) and [fight 24](https://www.fflogs.com/reports/TMrxAhWjPvykqZ1z#fight=24) show the two sets of egis and effect 5074. The [duty guide](https://ffxiv.gamerescape.com/wiki/I_Could_Have_Tranced_All_Night) explains the meditations. Status 908 counts the first five. The sixth grants Dreadwyrm Trance. The Ascian survives. |
| 148 - A Flare for the Dramatic | 67641 | 503 | [Fight 111](https://www.fflogs.com/reports/cC73Dk9Mnp6jNRBy#fight=111) shows the first Sea of Pitch at 20.5 s, Meteor Impact at 41.7 s, impact at 50.7 s and debris at 59.9 s. [Fight 1](https://www.fflogs.com/reports/M7rnj6VdQkTA4Fqg#fight=1) has a longer rotation. The four Ascians count for victory. The comet and pitch are effect sources. |

## Limits of the reconstruction

The sample covers 25 report and territory combinations. The 36 distinct combat NPC bases account for 45 placements with observed maximum HP. The hidden trance effect is an additional noncombat actor. Primal Burdens uses the 2021 values, before the stat squish. The other samples are newer. No 3.x event sample was available. Later Ruin and Ruin II IDs 31085 and 31086 use 163 and 172 in this client.

FF Logs establishes who acted, who was hit and approximate ordering. HP gates, repeats beyond the recorded interval, fallback potencies, ally priorities and the timing of object availability are inferred. Some secondary actions and buffs remain unmodeled. The traces do not establish original 3.3 balance.

## Checks

Build the updated scripts and test executable with fresh runtime data. In an isolated test installation set `XIV_QUEST_BATTLE_TEST_ONLY=1` before starting the Sapphire smoke runner. It runs `testQuestBattles` and `testJobUnlocks`. These checks drive quest offers, battle prompts, actor and objective transitions, failure and retry. They advance the clock and control HP directly.

For a client check, follow quests 67636-67641 through the rescue and ambush objectives. Decline each challenge once. At level 58 try leaving the pocket during meditation and clearing the trio early. At level 60 verify both warning bars, pitch and the delayed comet burst, then return to Dancing Wolf and Y'mhitra.
