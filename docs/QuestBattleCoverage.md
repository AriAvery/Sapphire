# Solo duty evidence through 3.3

The report links point to player runs. Counts refer to actor placements matched by NPC base ID and to configured ambient action rules, including friendly actors. A report can cover only part of a duty. The six previously reviewed Summoner battles are outside this pass.

The local QuestBattle and Level sheets determine layout IDs and positions. NPC names, maximum HP and damaging casts come from the linked runs where they match the client. Initial timers and repeat intervals are estimates from relative event times. HP from newer reports can differ from original values. Existing authored tuning, scripted actors and unique rotations take precedence over a direct import. Unmatched actors and unavailable actions remain unverified.

New encounters model combat groups, selected interactions and quest progression. Their wave triggers, protection rules, healing, movement and phase timing need in-client validation. Scripted cinematics, optional dialogue, special gauges and non-combat failures cannot be recovered from combat records alone.

The standard-gear Rogue simulations failed all five runs per duty with the imported HP values in Slave to the Code, Grinners in the Mist and Cloying Victory. These duties keep the recorded abilities but use level-based HP for one, three and five enemies respectively. All 15 runs then cleared. Use the XIV_QUEST_SIMULATION_TEST_ONLY test mode to repeat the combat and quest checks.

## Scope and limits

Of 104 existing timelines reviewed, 90 changed and 14 retained their existing rules. The updated timelines have 750 HP assignments, 50 corrected names and 1,050 added ambient action rules. The 36 new duties add 606 actor placements and 631 ambient rules. These counts refer to placements and rules, so repeated enemies and abilities can occur more than once.

Eight of 1,672 placements did not appear under the same base ID in the sampled events.

* On Holy Ground has one ally and two enemies without matches (4004498, 4004494, 4004495).
* Always Bet on Black has three voidgates and a possible reinforcement without matches (4278142, 4278143, 4278156, 4278157).
* Hands of Healing uses an invisible helper (5910322).

The combat samples cannot establish a full historical replay. Examples still needing a client check include the stealth rules in Spearheading Initiatives, commands and mortar timing in The Power of a Tourney, the Graoully flight phase in Dragoon's Fate and the hostage sequence in As Goes Light, So Goes Darkness. Some field names, combat grouping, dialogue selection and objective timings are approximations. The quest scripts cover the required route and do not play every optional scene.

The Heavensward story scripts now connect An Illuminati Incident to both battles. Chimerical Maintenance leads to Close Encounters of the VIth Kind. After Fetters of Lament and Heavensward, the 3.1 chain leads through Against the Dying of the Light to As Goes Light, So Goes Darkness. The Great Gubal Library, the Aetherochemical Research Facility and the Singularity Reactor require actual clears at their respective story objectives.

The three supporting duties use authored encounter groups, placements, timers and HP. The Library has eleven encounters, the Facility has nine encounters and three transfers, and the Reactor has six combat stages. Full boss mechanics, unique treasure tables, optional scenes and in-client traversal remain outside this coverage.

## Checks

The isolated Release run with `XIV_HW_MSQ_TEST_ONLY=1` passed the 20-quest chain from Leaving Idyllshire through As Goes Light, So Goes Darkness. It exercised offer availability, journal changes, 25 field enemies, three duty unlocks and returns, repeat clears, both solo prompts and completion handlers, and final rewards. The tests place a player at each objective, simulate enemy defeats and invoke duty completion. Separate instance tests cover the three combat routes and both solo battles. Client walking, flight, local cutscenes, difficulty and door collision still need a graphical playthrough.

The isolated Release suite with `XIV_QUEST_BATTLE_TEST_ONLY=1` exercised all 146 quest battle IDs, including the previous six Summoner duties. It checked the 36 new entry prompts and cancellation, director progression, interrupted interactions, selected lethal threshold crossings, protected actor failure, Rielle's server paths, cleanup and completion. The new job reward tests cover Machinist, Astrologian and Dark Knight. Tests set enemy HP to exercise triggers. They do not measure encounter difficulty or demonstrate a full playthrough of the job quest chains.

## Public report index

| Duty | Quest | FF Logs | Matched | Total | Rules | Changes |
| --- | --- | --- | ---: | ---: | ---: | --- |
| 2 | The One That Got Away | [1](https://www.fflogs.com/reports/nX9xpWPdDMGgk26m#fight=3) [2](https://www.fflogs.com/reports/rWvxMpwHFtBPbRZL#fight=8) | 3 | 3 | 3 | 3 HP, 3 casts |
| 3 | The One That Got Away | [1](https://www.fflogs.com/reports/nX9xpWPdDMGgk26m#fight=4) [2](https://www.fflogs.com/reports/rWvxMpwHFtBPbRZL#fight=9) | 3 | 3 | 8 | 3 HP, 8 casts |
| 4 | Homecoming | [1](https://www.fflogs.com/reports/NhaMxqpmnyt1HXFv#fight=171) [2](https://www.fflogs.com/reports/rWvxMpwHFtBPbRZL#fight=7) | 3 | 3 | 4 | 3 HP, 4 casts |
| 5 | To Catch a Poacher | [1](https://www.fflogs.com/reports/NhaMxqpmnyt1HXFv#fight=24) [2](https://www.fflogs.com/reports/rWvxMpwHFtBPbRZL#fight=6) | 3 | 3 | 3 | 3 HP, 3 casts |
| 6 | Violators Will Be Shot | [1](https://www.fflogs.com/reports/j2wtqFLkmMpryKaD#fight=60) [2](https://www.fflogs.com/reports/rWvxMpwHFtBPbRZL#fight=5) | 3 | 3 | 4 | 3 HP, 4 casts |
| 7 | A Dangerous Proposition | [1](https://www.fflogs.com/reports/B9xRZ6J3qXACTcQy#fight=54) [2](https://www.fflogs.com/reports/F24WRADtrQj7mCdN#fight=19) | 5 | 5 | 3 | 5 HP, 3 casts |
| 8 | Lance of Destiny | [1](https://www.fflogs.com/reports/4rLX8d7CkgAZNpxm#fight=192) [2](https://www.fflogs.com/reports/F24WRADtrQj7mCdN#fight=35) | 3 | 3 | 1 | 3 HP, 1 casts |
| 9 | Proof of Might | [1](https://www.fflogs.com/reports/4rLX8d7CkgAZNpxm#fight=215) [2](https://www.fflogs.com/reports/pFfRmDqvQYZBdJKW#fight=35) | 4 | 4 | 1 | 4 HP, 1 casts |
| 10 | Proof of Might | [1](https://www.fflogs.com/reports/4rLX8d7CkgAZNpxm#fight=216) [2](https://www.fflogs.com/reports/pFfRmDqvQYZBdJKW#fight=36) | 3 | 3 | 1 | 3 HP, 1 casts |
| 11 | Chasing Shadows | [1](https://www.fflogs.com/reports/NnaJYMX46Z72Gpwg#fight=9) [2](https://www.fflogs.com/reports/rZ3RHWxjbG82JVwM#fight=20) | 15 | 15 | 10 | 10 casts |
| 12 | To Guard a Guardian | [1](https://www.fflogs.com/reports/9KLqgMjC2Qb7xAhW#fight=2) [2](https://www.fflogs.com/reports/rZ3RHWxjbG82JVwM#fight=81) | 22 | 22 | 9 | Reviewed |
| 13 | Nouveau Riche | [1](https://www.fflogs.com/reports/B81DLkzaYtZRfxM3#fight=298) [2](https://www.fflogs.com/reports/jdTpnr9HkWcDVLv4#fight=81) | 13 | 13 | 18 | 13 HP, 18 casts |
| 14 | Leia's Legacy | [1](https://www.fflogs.com/reports/KCr6dPq41DhZbALB#fight=80) [2](https://www.fflogs.com/reports/rZ3RHWxjbG82JVwM#fight=78) | 5 | 5 | 1 | Reviewed |
| 15 | Spirithold Broken | [1](https://www.fflogs.com/reports/KCr6dPq41DhZbALB#fight=55) [2](https://www.fflogs.com/reports/rZ3RHWxjbG82JVwM#fight=39) | 1 | 1 | 2 | 2 casts |
| 16 | Trial by Water | [1](https://www.fflogs.com/reports/9KLqgMjC2Qb7xAhW#fight=13) [2](https://www.fflogs.com/reports/rZ3RHWxjbG82JVwM#fight=73) | 16 | 16 | 4 | Reviewed |
| 17 | In Nature's Embrace | [1](https://www.fflogs.com/reports/CMGQca1fzmpbJ3jA#fight=16) [2](https://www.fflogs.com/reports/M1b6nzwYt9QqcRVC#fight=5) | 6 | 6 | 6 | Reviewed |
| 18 | Way Down in the Hole | [1](https://www.fflogs.com/reports/B81DLkzaYtZRfxM3#fight=128) [2](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=22) | 1 | 1 | 0 | 1 HP |
| 19 | Ul'dah's Most Wanted | [1](https://www.fflogs.com/reports/FA6G2Mm3jKBPRYtf#fight=43) [2](https://www.fflogs.com/reports/Yzbvy4ZCMhnpr8gA#fight=9) | 8 | 8 | 2 | 2 casts |
| 20 | That Old Familiar Feeling | [1](https://www.fflogs.com/reports/6ZT1pJ7CYcBX3QnR#fight=11) [2](https://www.fflogs.com/reports/FA6G2Mm3jKBPRYtf#fight=82) | 22 | 22 | 12 | 22 HP, 12 casts |
| 21 | The Face of Thal | [1](https://www.fflogs.com/reports/FA6G2Mm3jKBPRYtf#fight=93) [2](https://www.fflogs.com/reports/NLdRx3wct4y2a1fq#fight=23) | 31 | 31 | 29 | 31 HP, 29 casts |
| 22 | On Holy Ground | [1](https://www.fflogs.com/reports/NLdRx3wct4y2a1fq#fight=30) [2](https://www.fflogs.com/reports/rMFjTW4CtLV3npPm#fight=23) | 1 | 4 | 0 | 1 HP |
| 23 | The Rematch | [1](https://www.fflogs.com/reports/47J6dnwH2WK8aGzV#fight=40) [2](https://www.fflogs.com/reports/NLdRx3wct4y2a1fq#fight=71) | 18 | 18 | 34 | 16 HP, 34 casts |
| 24 | Victory in Peril | [1](https://www.fflogs.com/reports/dXrhQpDFCNw2f74a#fight=22) [2](https://www.fflogs.com/reports/dg9bqWHAGaLfxmpP#fight=52) | 11 | 11 | 18 | 11 HP, 18 casts |
| 25 | Axe in the Stone | [1](https://www.fflogs.com/reports/dg9bqWHAGaLfxmpP#fight=31) [2](https://www.fflogs.com/reports/gpMqPGR6tZKBH8yd#fight=23) | 21 | 21 | 8 | 21 HP, 8 casts |
| 26 | The Mountain That Strides | [1](https://www.fflogs.com/reports/dg9bqWHAGaLfxmpP#fight=63) [2](https://www.fflogs.com/reports/gpMqPGR6tZKBH8yd#fight=45) | 18 | 18 | 8 | 18 HP, 8 casts |
| 27 | Bleeder of the Pack | [1](https://www.fflogs.com/reports/CcxWraJGAP6YHw24#fight=73) [2](https://www.fflogs.com/reports/gpMqPGR6tZKBH8yd#fight=48) | 25 | 25 | 11 | 25 HP, 11 casts |
| 28 | Bringing Down the Mountain | [1](https://www.fflogs.com/reports/CcxWraJGAP6YHw24#fight=79) [2](https://www.fflogs.com/reports/gpMqPGR6tZKBH8yd#fight=80) | 21 | 21 | 11 | 21 HP, 11 casts |
| 29 | Just Deserts | [1](https://www.fflogs.com/reports/dXrhQpDFCNw2f74a#fight=13) [2](https://www.fflogs.com/reports/dg9bqWHAGaLfxmpP#fight=29) | 1 | 1 | 2 | 1 HP, 2 casts |
| 30 | The Spirit Is Willing | [1](https://www.fflogs.com/reports/8R1Wnt2mzZj7wKQY#fight=79) [2](https://www.fflogs.com/reports/n8kV7tMzBTdh4R1L#fight=51) [3](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=64) | 16 | 16 | 14 | 16 HP, 14 casts |
| 31 | Keeping the Spirit Alive | [1](https://www.fflogs.com/reports/9z4LGZbaVdTDXCpv#fight=58) [2](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=75) | 3 | 3 | 4 | 3 HP, 4 casts |
| 32 | Star-crossed Rivals | [1](https://www.fflogs.com/reports/DbHj4BJRd7aTfX6v#fight=156) [2](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=93) | 9 | 9 | 13 | 9 HP, 13 casts |
| 33 | Return of the Holyfist | [1](https://www.fflogs.com/reports/DbHj4BJRd7aTfX6v#fight=159) [2](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=106) | 3 | 3 | 6 | 3 HP, 6 casts |
| 34 | Return of the Holyfist | [1](https://www.fflogs.com/reports/DbHj4BJRd7aTfX6v#fight=162) [2](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=109) | 20 | 20 | 30 | 20 HP, 30 casts |
| 35 | Lurkers in the Grotto | [1](https://www.fflogs.com/reports/FA6G2Mm3jKBPRYtf#fight=123) [2](https://www.fflogs.com/reports/dXrhQpDFCNw2f74a#fight=6) | 8 | 8 | 5 | 5 casts |
| 36 | Feint and Strike | [1](https://www.fflogs.com/reports/dXrhQpDFCNw2f74a#fight=24) [2](https://www.fflogs.com/reports/dg9bqWHAGaLfxmpP#fight=64) | 21 | 21 | 47 | 21 HP, 47 casts |
| 37 | Underneath the Sultantree | [1](https://www.fflogs.com/reports/B81DLkzaYtZRfxM3#fight=126) [2](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=19) | 8 | 8 | 5 | 5 casts |
| 38 | Duty, Honor, Country | [1](https://www.fflogs.com/reports/B81DLkzaYtZRfxM3#fight=158) [2](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=95) | 21 | 21 | 35 | 21 HP, 35 casts |
| 39 | Oh Captain, My Captain | [1](https://www.fflogs.com/reports/B81DLkzaYtZRfxM3#fight=146) [2](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=82) | 5 | 5 | 9 | 5 HP, 9 casts |
| 40 | The Threat of Superiority | [1](https://www.fflogs.com/reports/B81DLkzaYtZRfxM3#fight=173) [2](https://www.fflogs.com/reports/jxCrdKkBTw6NHy4G#fight=2) | 10 | 10 | 6 | 10 HP, 6 casts |
| 41 | The Threat of Perplexity | [1](https://www.fflogs.com/reports/B81DLkzaYtZRfxM3#fight=176) [2](https://www.fflogs.com/reports/jxCrdKkBTw6NHy4G#fight=4) | 4 | 4 | 5 | 4 HP, 5 casts |
| 42 | The Hidden Chapter | [1](https://www.fflogs.com/reports/B81DLkzaYtZRfxM3#fight=181) [2](https://www.fflogs.com/reports/jxCrdKkBTw6NHy4G#fight=5) | 7 | 7 | 1 | 7 HP, 1 casts |
| 43 | Facing Your Demons | [1](https://www.fflogs.com/reports/B81DLkzaYtZRfxM3#fight=183) [2](https://www.fflogs.com/reports/jxCrdKkBTw6NHy4G#fight=7) | 8 | 8 | 26 | 8 HP, 26 casts |
| 44 | Into a Copper Hell | [1](https://www.fflogs.com/reports/B81DLkzaYtZRfxM3#fight=180) [2](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=196) | 3 | 3 | 3 | 3 casts |
| 45 | Lord of the Inferno | [1](https://www.fflogs.com/reports/B81DLkzaYtZRfxM3#fight=269) [2](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=203) | 26 | 26 | 23 | 1 names, 23 casts |
| 46 | The Company You Keep (Twin Adder) | [1](https://www.fflogs.com/reports/gJ6FNXBADTH2hxdv#fight=306) [2](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=207) | 7 | 7 | 15 | 7 HP, 15 casts |
| 47 | The Company You Keep (Immortal Flames) | [1](https://www.fflogs.com/reports/7cDaCNMRT8GPqz4K#fight=16) [2](https://www.fflogs.com/reports/B81DLkzaYtZRfxM3#fight=272) | 7 | 7 | 14 | 7 HP, 14 casts |
| 48 | The Company You Keep (Maelstrom) | [1](https://www.fflogs.com/reports/4WwQjJthAkmdap1G#fight=11) [2](https://www.fflogs.com/reports/QDyB4HPpTrxYJ8dG#fight=111) | 7 | 7 | 15 | 7 HP, 15 casts |
| 50 | Tactical Planning | [1](https://www.fflogs.com/reports/dXrhQpDFCNw2f74a#fight=27) [2](https://www.fflogs.com/reports/j2wtqFLkmMpryKaD#fight=83) | 11 | 11 | 5 | 11 HP, 1 names, 5 casts |
| 51 | Over the Rails | [1](https://www.fflogs.com/reports/dXrhQpDFCNw2f74a#fight=29) [2](https://www.fflogs.com/reports/j2wtqFLkmMpryKaD#fight=86) | 21 | 21 | 17 | 21 HP, 1 names, 17 casts |
| 52 | Pincer Maneuver | [1](https://www.fflogs.com/reports/dXrhQpDFCNw2f74a#fight=30) [2](https://www.fflogs.com/reports/jLyMmcBFJ21A7nxt#fight=19) | 24 | 24 | 25 | 24 HP, 1 names, 25 casts |
| 53 | Sinking Doesmaga | [1](https://www.fflogs.com/reports/jLyMmcBFJ21A7nxt#fight=26) [2](https://www.fflogs.com/reports/wqQtFpvJjTaPXAbn#fight=6) | 19 | 19 | 20 | 18 HP, 1 names, 20 casts |
| 54 | Wind Trial | [1](https://www.fflogs.com/reports/9KLqgMjC2Qb7xAhW#fight=8) [2](https://www.fflogs.com/reports/rZ3RHWxjbG82JVwM#fight=66) | 6 | 6 | 2 | Reviewed |
| 55 | Lance of Destiny | [1](https://www.fflogs.com/reports/4rLX8d7CkgAZNpxm#fight=195) [2](https://www.fflogs.com/reports/F24WRADtrQj7mCdN#fight=39) | 3 | 3 | 2 | 3 HP, 2 casts |
| 56 | Like Mother, Like Daughter | [1](https://www.fflogs.com/reports/M1b6nzwYt9QqcRVC#fight=1) [2](https://www.fflogs.com/reports/gJ6FNXBADTH2hxdv#fight=302) | 14 | 14 | 7 | Reviewed |
| 57 | Brotherly Love | [1](https://www.fflogs.com/reports/B81DLkzaYtZRfxM3#fight=292) [2](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=246) | 6 | 6 | 12 | 6 HP, 12 casts |
| 58 | Big Trouble in Little Ala Mhigo | [1](https://www.fflogs.com/reports/B81DLkzaYtZRfxM3#fight=317) [2](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=264) | 6 | 6 | 9 | 6 HP, 9 casts |
| 59 | The Lominsan Way | [1](https://www.fflogs.com/reports/B81DLkzaYtZRfxM3#fight=378) [2](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=274) | 3 | 3 | 1 | 3 HP, 1 casts |
| 60 | In the Eyes of Gods and Men | [1](https://www.fflogs.com/reports/QDyB4HPpTrxYJ8dG#fight=186) [2](https://www.fflogs.com/reports/kjQYKg2zaFqr1mRL#fight=87) | 6 | 6 | 11 | 6 HP, 11 casts |
| 61 | The Heretic among Us | [1](https://www.fflogs.com/reports/QDyB4HPpTrxYJ8dG#fight=237) [2](https://www.fflogs.com/reports/kjQYKg2zaFqr1mRL#fight=101) | 4 | 4 | 6 | 4 HP, 6 casts |
| 62 | Notorious Biggs | [1](https://www.fflogs.com/reports/kjQYKg2zaFqr1mRL#fight=130) [2](https://www.fflogs.com/reports/m4CHtyGLZQ6KBzYW#fight=40) | 13 | 13 | 16 | 13 HP, 16 casts |
| 63 | Fool Me Twice | [1](https://www.fflogs.com/reports/m4CHtyGLZQ6KBzYW#fight=71) [2](https://www.fflogs.com/reports/rTD18F4xGVLAb7C9#fight=30) | 8 | 8 | 6 | 8 HP, 6 casts |
| 64 | Every Little Thing She Does Is Magitek | [1](https://www.fflogs.com/reports/RNCXfzkhVjp4mZ1q#fight=1) [2](https://www.fflogs.com/reports/m4CHtyGLZQ6KBzYW#fight=73) | 6 | 6 | 16 | 6 HP, 16 casts |
| 65 | Escape from Castrum Centri | [1](https://www.fflogs.com/reports/RNCXfzkhVjp4mZ1q#fight=4) [2](https://www.fflogs.com/reports/m4CHtyGLZQ6KBzYW#fight=74) | 17 | 17 | 39 | 17 HP, 39 casts |
| 66 | Pride and Duty (Will Take You from the Mountain) | [1](https://www.fflogs.com/reports/CcxWraJGAP6YHw24#fight=81) [2](https://www.fflogs.com/reports/gpMqPGR6tZKBH8yd#fight=81) | 25 | 25 | 13 | 25 HP, 13 casts |
| 67 | How to Quit You | [1](https://www.fflogs.com/reports/4rxdRXn7WtNGVygT#fight=75) [2](https://www.fflogs.com/reports/mzn1YJkVA3CvhrdG#fight=36) | 14 | 14 | 15 | 14 HP, 15 casts |
| 68 | Parley in the Sagolii | [1](https://www.fflogs.com/reports/CcxWraJGAP6YHw24#fight=72) [2](https://www.fflogs.com/reports/m4CHtyGLZQ6KBzYW#fight=187) | 5 | 5 | 0 | 5 HP |
| 69 | Keeping the Oath | [1](https://www.fflogs.com/reports/RNCXfzkhVjp4mZ1q#fight=37) [2](https://www.fflogs.com/reports/m4CHtyGLZQ6KBzYW#fight=189) | 12 | 12 | 25 | 12 HP, 25 casts |
| 70 | Brother from Another Mother | [1](https://www.fflogs.com/reports/bCK7yafAcx89BvTX#fight=10) [2](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=216) | 10 | 10 | 3 | 10 HP, 3 casts |
| 71 | Five Easy Pieces | [1](https://www.fflogs.com/reports/xKHdb74ADaFRpPzc#fight=228) [2](https://www.fflogs.com/reports/xkrPaqT4HN9fgdLX#fight=219) | 5 | 5 | 6 | 5 HP, 6 casts |
| 72 | Into the Dragon's Maw | [1](https://www.fflogs.com/reports/Qa9DMgkzZyfrNnc8#fight=109) [2](https://www.fflogs.com/reports/m4CHtyGLZQ6KBzYW#fight=180) | 4 | 4 | 2 | 4 names, 4 HP, 2 casts |
| 73 | The Voidgate Breathes Gloomy | [1](https://www.fflogs.com/reports/LYZTb7vpkatm69BM#fight=31) [2](https://www.fflogs.com/reports/hj1z4MXwA2VLDkqH#fight=4) | 11 | 11 | 6 | 6 HP, 6 casts |
| 74 | Always Bet on Black | [1](https://www.fflogs.com/reports/8jD2G4T6KLWwXqCR#fight=20) [2](https://www.fflogs.com/reports/LYZTb7vpkatm69BM#fight=66) | 6 | 10 | 18 | 6 HP, 18 casts |
| 75 | Seer Folly | [1](https://www.fflogs.com/reports/CMGQca1fzmpbJ3jA#fight=17) [2](https://www.fflogs.com/reports/M1b6nzwYt9QqcRVC#fight=7) | 12 | 12 | 8 | Reviewed |
| 76 | Heart of the Forest | [1](https://www.fflogs.com/reports/QDyB4HPpTrxYJ8dG#fight=286) [2](https://www.fflogs.com/reports/fr6W4tcKgj2ThFyM#fight=74) | 20 | 20 | 7 | Reviewed |
| 77 | Doing It the Bard Way | [1](https://www.fflogs.com/reports/KLAzhBnmMZrFvQjV#fight=26) [2](https://www.fflogs.com/reports/afAHDjQr4NMThx9V#fight=23) | 5 | 5 | 6 | 5 HP, 6 casts |
| 78 | Requiem for the Fallen | [1](https://www.fflogs.com/reports/BJQF8Yw6rNMHALby#fight=4) [2](https://www.fflogs.com/reports/KLAzhBnmMZrFvQjV#fight=35) | 11 | 11 | 9 | 11 HP, 4 names, 9 casts |
| 83 | Forgotten but Not Gone | [1](https://www.fflogs.com/reports/6T1j7h4dWRP8rHGp#fight=76) [2](https://www.fflogs.com/reports/zDyRjNYZKbCatTGF#fight=497) | 10 | 10 | 11 | 10 HP, 11 casts |
| 84 | The Consequences of Anger | [1](https://www.fflogs.com/reports/6T1j7h4dWRP8rHGp#fight=85) [2](https://www.fflogs.com/reports/zDyRjNYZKbCatTGF#fight=499) | 7 | 7 | 15 | 7 HP, 15 casts |
| 85 | The Beast Within | [1](https://www.fflogs.com/reports/6T1j7h4dWRP8rHGp#fight=96) [2](https://www.fflogs.com/reports/j3wTCprDNmkzb9tX#fight=12) | 13 | 13 | 10 | 13 HP, 10 casts |
| 86 | History Repeating | [1](https://www.fflogs.com/reports/kjQYKg2zaFqr1mRL#fight=106) [2](https://www.fflogs.com/reports/m4CHtyGLZQ6KBzYW#fight=13) | 12 | 12 | 12 | 12 casts |
| 89 | Guardian of Eorzea | [1](https://www.fflogs.com/reports/KCr6dPq41DhZbALB#fight=211) [2](https://www.fflogs.com/reports/rTR3NZy4avB1gKw2#fight=37) | 2 | 2 | 5 | 5 casts |
| 90 | Stray into the Shadows | [1](https://www.fflogs.com/reports/PXzVmH1aBKwDYTNc#fight=66) [2](https://www.fflogs.com/reports/abBRHGhk73NgTfVt#fight=61) | 5 | 5 | 2 | 5 HP, 2 casts |
| 91 | Stifled Screams | [1](https://www.fflogs.com/reports/3F6mYzq9dLH1DvrP#fight=6) [2](https://www.fflogs.com/reports/PXzVmH1aBKwDYTNc#fight=70) [3](https://www.fflogs.com/reports/cRdMxP3aGQZ1hVY6#fight=287) | 6 | 6 | 2 | 6 HP, 2 casts |
| 92 | Slave to the Code | [1](https://www.fflogs.com/reports/FAJcXqmpt4VWMrzZ#fight=15) [2](https://www.fflogs.com/reports/PXzVmH1aBKwDYTNc#fight=74) [3](https://www.fflogs.com/reports/cRdMxP3aGQZ1hVY6#fight=293) | 6 | 6 | 8 | 5 HP, 8 casts |
| 93 | Grinners in the Mist | [1](https://www.fflogs.com/reports/83bd4r6jV2nHXTGa#fight=3) [2](https://www.fflogs.com/reports/FAJcXqmpt4VWMrzZ#fight=19) [3](https://www.fflogs.com/reports/cRdMxP3aGQZ1hVY6#fight=298) | 7 | 7 | 12 | 4 HP, 2 names, 12 casts |
| 94 | Sweet Sorrows | [1](https://www.fflogs.com/reports/3NhCaA976LmJF2vw#fight=8) [2](https://www.fflogs.com/reports/83bd4r6jV2nHXTGa#fight=5) | 6 | 6 | 6 | 2 names, 6 HP, 6 casts |
| 95 | Cloying Victory | [1](https://www.fflogs.com/reports/83bd4r6jV2nHXTGa#fight=8) [2](https://www.fflogs.com/reports/vHfnMpBtRNVWbLX4#fight=99) | 9 | 9 | 19 | 4 HP, 1 names, 19 casts |
| 96 | My First Mudra | [1](https://www.fflogs.com/reports/abBRHGhk73NgTfVt#fight=217) [2](https://www.fflogs.com/reports/vHfnMpBtRNVWbLX4#fight=106) | 6 | 6 | 4 | 6 HP, 4 casts |
| 97 | Once Upon a Time in Doma | [1](https://www.fflogs.com/reports/dvWbqm4JRfCGZagF#fight=9) [2](https://www.fflogs.com/reports/xkrPaqT4HN9fgdLX#fight=338) | 5 | 5 | 17 | 5 HP, 17 casts |
| 98 | Ninja Bathin' | [1](https://www.fflogs.com/reports/YWZPByGD8qMbNzKV#fight=10) [2](https://www.fflogs.com/reports/xkrPaqT4HN9fgdLX#fight=376) | 8 | 8 | 27 | 8 HP, 27 casts |
| 99 | The Crow Knows | [1](https://www.fflogs.com/reports/MGmH286V9T4cKXdy#fight=8) [2](https://www.fflogs.com/reports/yKca3TBpL6CvXHMw#fight=9) | 6 | 6 | 18 | 6 HP, 18 casts |
| 100 | Master and Student | [1](https://www.fflogs.com/reports/7q8wvVd4ADjXpzxk#fight=6) [2](https://www.fflogs.com/reports/D8FXxLRNCk9G3wnz#fight=14) | 8 | 8 | 25 | 8 HP, 5 names, 25 casts |
| 101 | The Reason Roaille | [1](https://www.fflogs.com/reports/rTR3NZy4avB1gKw2#fight=76) [2](https://www.fflogs.com/reports/tvV49dkQX7rqnTx2#fight=88) | 13 | 13 | 20 | 3 names, 20 casts |
| 102 | Duty and the Beast | [1](https://www.fflogs.com/reports/6cZmfYPvHVxCAbMD#fight=63) [2](https://www.fflogs.com/reports/mzn1YJkVA3CvhrdG#fight=91) | 1 | 1 | 1 | New |
| 103 | And My Axe | [1](https://www.fflogs.com/reports/aw9VWKZRdnBTP8pz#fight=216) [2](https://www.fflogs.com/reports/mzn1YJkVA3CvhrdG#fight=107) | 21 | 21 | 27 | New |
| 104 | A Series of Unfortunate Events | [1](https://www.fflogs.com/reports/aw9VWKZRdnBTP8pz#fight=185) [2](https://www.fflogs.com/reports/fR9dyVj3wrvnDGXC#fight=12) | 9 | 9 | 5 | 9 HP, 7 names, 5 casts |
| 105 | Divine Intervention | [1](https://www.fflogs.com/reports/aw9VWKZRdnBTP8pz#fight=191) [2](https://www.fflogs.com/reports/qFd3rPvctLaBMJD6#fight=17) | 3 | 3 | 5 | 5 casts |
| 106 | Keeping the Flame Alive | [1](https://www.fflogs.com/reports/3zM6a7KHtRdpC1Qq#fight=110) [2](https://www.fflogs.com/reports/aw9VWKZRdnBTP8pz#fight=194) | 9 | 9 | 34 | 9 HP, 4 names, 34 casts |
| 107 | Familiar Faces | [1](https://www.fflogs.com/reports/289z4YwX7ctBbpWN#fight=30) [2](https://www.fflogs.com/reports/tg7ATbQcv6GHNVWq#fight=100) | 15 | 15 | 9 | Reviewed |
| 108 | Sounding Out the Amphitheatre | [1](https://www.fflogs.com/reports/HApg2GMch6nTPaz7#fight=5) [2](https://www.fflogs.com/reports/aw9VWKZRdnBTP8pz#fight=203) | 14 | 14 | 31 | 14 HP, 8 names, 31 casts |
| 109 | Fire and Blood | [1](https://www.fflogs.com/reports/289z4YwX7ctBbpWN#fight=28) [2](https://www.fflogs.com/reports/dhDvGVM86ftyZ9zx#fight=1) | 11 | 11 | 7 | Reviewed |
| 110 | Close Encounters of the VIth Kind | [1](https://www.fflogs.com/reports/289z4YwX7ctBbpWN#fight=79) [2](https://www.fflogs.com/reports/tg7ATbQcv6GHNVWq#fight=113) | 11 | 11 | 24 | New |
| 111 | At the End of Our Hope | [1](https://www.fflogs.com/reports/GNqkgHwXtCrfy7Dd#fight=87) [2](https://www.fflogs.com/reports/qFd3rPvctLaBMJD6#fight=13) | 8 | 8 | 5 | 5 names, 8 HP, 5 casts |
| 112 | An Illuminati Incident | [1](https://www.fflogs.com/reports/289z4YwX7ctBbpWN#fight=52) [2](https://www.fflogs.com/reports/xTYvn3pdNFzfL6wD#fight=141) | 30 | 30 | 8 | Reviewed |
| 113 | Quarantine | [1](https://www.fflogs.com/reports/6T1j7h4dWRP8rHGp#fight=100) [2](https://www.fflogs.com/reports/qFd3rPvctLaBMJD6#fight=4) | 2 | 2 | 11 | New |
| 114 | Destruction in the Name of Justice | [1](https://www.fflogs.com/reports/tBq9N6FGbaCdp3kL#fight=34) [2](https://www.fflogs.com/reports/yM4XA1wntv7WP8rg#fight=14) | 17 | 17 | 7 | Reviewed |
| 115 | A Journey of Purification | [1](https://www.fflogs.com/reports/9fz4PFWa1pyVQnct#fight=1) [2](https://www.fflogs.com/reports/KP94LNtqfbz3HZJT#fight=7) | 11 | 11 | 8 | Reviewed |
| 116 | Sworn Upon a Lance | [1](https://www.fflogs.com/reports/V4rR6C9J2xFZQPvh#fight=10) [2](https://www.fflogs.com/reports/qLy8rAZFJ1nGwhWR#fight=162) | 16 | 16 | 12 | New |
| 117 | Blood on the Sands | [1](https://www.fflogs.com/reports/136kmADnHwqfPtJY#fight=62) [2](https://www.fflogs.com/reports/XyaLV7bxNcj84FRQ#fight=271) | 22 | 22 | 1 | New |
| 118 | A Joye-ful Reunion | [1](https://www.fflogs.com/reports/XyaLV7bxNcj84FRQ#fight=355) [2](https://www.fflogs.com/reports/gpMqPGR6tZKBH8yd#fight=119) | 13 | 13 | 10 | New |
| 119 | Spearheading Initiatives | [1](https://www.fflogs.com/reports/3rHfpx6ZmWgajRBQ#fight=1) [2](https://www.fflogs.com/reports/AqnH38tcyMmjLFdV#fight=223) | 27 | 27 | 23 | New |
| 120 | Ewer Right | [1](https://www.fflogs.com/reports/g7TWyRanD4Zk6Vzb#fight=19) [2](https://www.fflogs.com/reports/nmYTyfQ3VBht2Mxb#fight=38) | 10 | 10 | 21 | New |
| 121 | Feather in the Cap | [1](https://www.fflogs.com/reports/1Y9FzxCfL4tPbMnZ#fight=27) [2](https://www.fflogs.com/reports/HZFpkfr7wWC4MK9V#fight=3) | 18 | 18 | 28 | New |
| 122 | When Gnaths Cry | [1](https://www.fflogs.com/reports/TXayqnMKLPCpZfrB#fight=41) [2](https://www.fflogs.com/reports/XQV3gbYLWNtqZ62k#fight=4) | 12 | 12 | 4 | New |
| 123 | Against the Shadow | [1](https://www.fflogs.com/reports/VcJ1mhrPWDFj4tRB#fight=49) [2](https://www.fflogs.com/reports/XvjKtJchzdMRbDB8#fight=18) | 5 | 5 | 12 | New |
| 124 | Ninja Assassin | [1](https://www.fflogs.com/reports/ZK73FzhHf8VycnYa#fight=32) [2](https://www.fflogs.com/reports/vRQ74x6nVCKM2wTm#fight=7) | 6 | 6 | 15 | New |
| 125 | This Little Sword of Mine | [1](https://www.fflogs.com/reports/7dWJYc1ZwP9rmCFy#fight=39) [2](https://www.fflogs.com/reports/Nb8f6RxVag12A9QD#fight=14) | 5 | 5 | 3 | New |
| 126 | The Defiant Ones | [1](https://www.fflogs.com/reports/tBq9N6FGbaCdp3kL#fight=40) [2](https://www.fflogs.com/reports/yM4XA1wntv7WP8rg#fight=49) | 21 | 21 | 36 | New |
| 127 | Master of Marksmanship | [1](https://www.fflogs.com/reports/136kmADnHwqfPtJY#fight=47) [2](https://www.fflogs.com/reports/dhDvGVM86ftyZ9zx#fight=3) | 16 | 16 | 4 | New |
| 128 | Securing the Locks | [1](https://www.fflogs.com/reports/136kmADnHwqfPtJY#fight=59) [2](https://www.fflogs.com/reports/H6Ck7vthp4mdYFcZ#fight=33) | 43 | 43 | 14 | New |
| 129 | The Power of a Tourney | [1](https://www.fflogs.com/reports/136kmADnHwqfPtJY#fight=65) [2](https://www.fflogs.com/reports/XyaLV7bxNcj84FRQ#fight=276) | 31 | 31 | 57 | New |
| 130 | Rise of the Machinists | [1](https://www.fflogs.com/reports/NbXAK4ZMn9PHLvad#fight=11) [2](https://www.fflogs.com/reports/j2wtqFLkmMpryKaD#fight=95) | 32 | 32 | 11 | New |
| 131 | In Her Defense | [1](https://www.fflogs.com/reports/TZv6LPRYjznFGd3B#fight=12) [2](https://www.fflogs.com/reports/pW7G4PNZzXxYTd3y#fight=9) | 20 | 20 | 22 | New |
| 132 | Appetite for Destruction | [1](https://www.fflogs.com/reports/VcJ1mhrPWDFj4tRB#fight=53) [2](https://www.fflogs.com/reports/XvjKtJchzdMRbDB8#fight=44) | 17 | 17 | 30 | New |
| 133 | The Ballad of Oblivion | [1](https://www.fflogs.com/reports/2JajNm7pBkCgHDh8#fight=90) [2](https://www.fflogs.com/reports/7NPArtdKVc4fvmqQ#fight=13) | 4 | 4 | 11 | New |
| 134 | Hands of Healing | [1](https://www.fflogs.com/reports/289z4YwX7ctBbpWN#fight=41) [2](https://www.fflogs.com/reports/9fz4PFWa1pyVQnct#fight=7) | 16 | 17 | 6 | Reviewed |
| 135 | Forward, the Royal Marines | [1](https://www.fflogs.com/reports/4NGPLfMbJ2ZBYVQ8#fight=60) [2](https://www.fflogs.com/reports/mK3XRNVYMFCH2j87#fight=2) | 18 | 18 | 23 | New |
| 136 | Heroic Reprise | [1](https://www.fflogs.com/reports/C9t7FvfkxL2pXzTK#fight=6) [2](https://www.fflogs.com/reports/qyQ8jw9bkA1KtC34#fight=59) | 24 | 24 | 5 | New |
| 137 | Declaration of Blood | [1](https://www.fflogs.com/reports/9TwWyAPqb3dVGhKg#fight=10) [2](https://www.fflogs.com/reports/qyQ8jw9bkA1KtC34#fight=63) | 13 | 13 | 3 | New |
| 138 | Kindred Spirits | [1](https://www.fflogs.com/reports/RVxD78d9qJMCn4FL#fight=31) [2](https://www.fflogs.com/reports/qyQ8jw9bkA1KtC34#fight=69) | 13 | 13 | 13 | New |
| 139 | Absolution | [1](https://www.fflogs.com/reports/XyaLV7bxNcj84FRQ#fight=385) [2](https://www.fflogs.com/reports/qyQ8jw9bkA1KtC34#fight=76) | 32 | 32 | 44 | New |
| 140 | Big Sollerets to Fill | [1](https://www.fflogs.com/reports/7dWJYc1ZwP9rmCFy#fight=36) [2](https://www.fflogs.com/reports/YcDCpbzZgjWL14a2#fight=3) | 11 | 11 | 9 | New |
| 141 | The Hands of Fate | [1](https://www.fflogs.com/reports/1Y9FzxCfL4tPbMnZ#fight=47) [2](https://www.fflogs.com/reports/3rHfpx6ZmWgajRBQ#fight=17) | 17 | 17 | 20 | New |
| 142 | Dragoon's Fate | [1](https://www.fflogs.com/reports/XvjKtJchzdMRbDB8#fight=54) [2](https://www.fflogs.com/reports/qLy8rAZFJ1nGwhWR#fight=167) | 10 | 10 | 13 | New |
| 143 | Fortune Favors the Bole | [1](https://www.fflogs.com/reports/B9xRZ6J3qXACTcQy#fight=85) [2](https://www.fflogs.com/reports/F24WRADtrQj7mCdN#fight=50) | 24 | 24 | 23 | New |
| 144 | Slings and Arrows | [1](https://www.fflogs.com/reports/ZK2MwF1hz9apWdLg#fight=14) [2](https://www.fflogs.com/reports/xkrPaqT4HN9fgdLX#fight=308) | 17 | 17 | 32 | New |
| 145 | Ishgardian Justice | [1](https://www.fflogs.com/reports/TQB9aptGMcAdRjy1#fight=116) [2](https://www.fflogs.com/reports/xTYvn3pdNFzfL6wD#fight=98) | 17 | 17 | 12 | New |
| 146 | Our Answer | [1](https://www.fflogs.com/reports/9TwWyAPqb3dVGhKg#fight=12) [2](https://www.fflogs.com/reports/qyQ8jw9bkA1KtC34#fight=65) | 12 | 12 | 14 | New |
| 147 | The Flame in the Abyss | [1](https://www.fflogs.com/reports/XyaLV7bxNcj84FRQ#fight=381) [2](https://www.fflogs.com/reports/qyQ8jw9bkA1KtC34#fight=75) | 8 | 8 | 5 | New |
| 150 | As Goes Light, So Goes Darkness | [1](https://www.fflogs.com/reports/289z4YwX7ctBbpWN#fight=85) [2](https://www.fflogs.com/reports/vnaTCYKmA8dG7hPp#fight=68) | 37 | 37 | 38 | New |
