# Virtual party job choices for the 3.3 client

The server uses the party member's effective level, resources, combo state, active effects and recast groups. The [Heavensward combat overview](https://forum.square-enix.com/ffxiv/threads/238399) and the following guides informed the priorities. The client action sheet and Sapphire's implemented actions determine what a member can actually cast. Health thresholds, timing margins and enmity margins are local tuning choices.

| Job and guide | Party behavior |
| --- | --- |
| [Paladin](https://forum.square-enix.com/ffxiv/threads/274429-Opener-Tips-Advices-How-to-play-PLD?mode=hybrid) | Establish hate in Shield Oath with the Halone chain. Use Goring Blade and Royal Authority with a lead. Favor Sword Oath while assisting. |
| [Warrior](https://ffxiv.consolegameswiki.com/wiki/Warrior_Guide/Heavensward) | Defiance for tanking, Deliverance for assisting. Spend full stacks on Inner Beast, Steel Cyclone or Fell Cleave. Use Maim combinations to avoid taking another tank's target. |
| [Dark Knight](https://ffxiv.consolegameswiki.com/wiki/Dark_Knight_Guide/Heavensward) | Use Grit when tanking, add Darkside with MP in reserve and recover MP with Syphon Strike. Use Power Slash to build threat and Souleater for recovery. |
| [White Mage](https://forum.square-enix.com/ffxiv/threads/272867-As-White-As-Snow-A-WHM-Guide?mode=threaded&p=3451136) | Save Benediction and Tetragrammaton for urgent healing, maintain Regen on an injured tank and use Assize for nearby wounded allies. |
| [Scholar](https://forum.square-enix.com/ffxiv/threads/235854) | Check Aetherflow and the actual recast before choosing Lustrate or Indomitability. Preserve existing shields and let the fairy act independently. |
| [Astrologian](https://primagames.com/tips/final-fantasy-14-heavensward-how-play-astrologian) | Prefer Diurnal with a Scholar, Nocturnal with a White Mage and complementary sects with another Astrologian. Use Essential Dignity on urgent targets and play cards during attack turns. |
| [Monk](https://ffxiv.consolegameswiki.com/wiki/Monk_Guide/A_Realm_Reborn) | Use Fists of Fire, Dragon Kick in Opo-opo form, rear Bootshine and flank Snap Punch. Use Rockbreaker in Coeurl form against groups. |
| [Dragoon](https://ffxiv.consolegameswiki.com/wiki/Dragoon_Guide/Heavensward) | Maintain Blood of the Dragon and follow Fang and Claw or Wheeling Thrust readiness. Spend duration on Geirskogul only with a margin. |
| [Ninja](https://forum.square-enix.com/ffxiv/threads/247323-Ninja-Heaven-Sword-%28And-Beyond%29/page27?p=3133213) | Use a poison, build mudras through the ordinary sign actions, extend Huton with Armor Crush and follow Suiton with Trick Attack. Avoid overwriting Storm's Eye. |
| [Bard](https://forum.square-enix.com/ffxiv/threads/269628-Level-60-Bard-Opener-Rotation-Please?p=3422440) | Use Wanderer's Minuet, refresh both personal bites with Iron Jaws and weave Empyreal Arrow and Sidewinder. |
| [Machinist](https://forum.square-enix.com/ffxiv/threads/253878-The-Machinist-Handbook) | Use Gauss Barrel, reload between shots, favor Clean Shot procs and weave Wildfire and Gauss abilities alongside turret commands. |
| [Black Mage](https://forum.square-enix.com/ffxiv/threads/246796-Black-Mage-Sanctuary-A-Guide-to-DPS) | Use Firestarter and Thundercloud, transition between fire and ice, refresh Enochian with Blizzard IV and preserve Astral Fire while casting Fire IV. |
| [Summoner](https://forum.square-enix.com/ffxiv/threads/231828-Connecting-the-DoTs-A-Summoner-Guide) | Use Bane to spread personal effects or Painflare against a verified pack. Keep the existing pet, Fester, Trance and Deathflare cycle on single targets. |

## Cross-class actions

Virtual members train donor classes in memory at their current effective level. On joining, changing job or syncing, they take the first unlocked choices that pass the ordinary additional-action checks. A level 50 or 60 job has five slots and a base class has ten. Earlier levels use the 3.3 ParamGrow limits. Donor training grants no enhanced traits and leaves the player's progression and action slots untouched.

| Job | Priorities at level 50 and above |
| --- | --- |
| Paladin | Foresight, Bloodbath, Mercy Stroke, Protect, Stoneskin |
| Warrior | Provoke, Convalescence, Internal Release, Second Wind, Awareness |
| Dark Knight | Provoke, Convalescence, Foresight, Bloodbath, Mercy Stroke |
| Monk | Invigorate, Blood for Blood, Bloodbath, Mercy Stroke, Foresight |
| Dragoon | Internal Release, Bloodbath, Second Wind, Mercy Stroke, Mantra |
| Bard and Ninja | Internal Release, Invigorate, Blood for Blood, Second Wind, Mantra |
| Machinist | Raging Strikes, Invigorate, Hawk's Eye, Blood for Blood, Quelling Strikes |
| White Mage | Swiftcast, Virus, Eye for an Eye, Surecast, Blizzard II |
| Scholar and Astrologian | Swiftcast, Protect, Aero, Stoneskin, Surecast |
| Black Mage | Raging Strikes, Quelling Strikes, Virus, Eye for an Eye, Physick |
| Summoner | Swiftcast, Raging Strikes, Quelling Strikes, Surecast, Blizzard II |

Equipping a skill makes it available when its conditions are met. For example, Physick supports a configured healing rule. White Mage prefers Holy for packs. A Monk with Enhanced Mantra gets priority over the borrowed version when in range. Tanks establish their stance before casting a party buff. Members save Swiftcast for a combat raise and use the normal cast if the cooldown is busy.

The focused suite checks the 13 jobs and nine base classes at levels 1, 15, 26, 34, 50 and 60. It also checks native and borrowed Provoke on separate adds, coordination of Swiftcast and Resurrection, and the longer cast when Swiftcast is unavailable.

## Guardrails and checks

* Keep the configured leader and party heal rules separate. An instant rescue can take priority over a group heal. Two allies in range still qualify for a group cast when no instant rescue is available.
* A tank holding an enemy can favor damage once the closest rival has less than three quarters of its hate and the lead has passed the opening threshold. An assisting tank waits one global cooldown for adds and holds back as its own threat approaches half of the leader's.
* Keep the party's explicit maximum range. At middle distance, short cone attacks can move closer against packs. Melee positioning follows the next global recast. The navigation planner retains control of collision, hazard avoidance and encounter objectives.
* In combat, any member with an available resurrection spell can raise the leader or a fallen companion. The party avoids duplicate casts and gives urgent healing and dodging priority. The player still accepts a raise manually.
* When combat ends, an unraised companion returns with full HP and MP after allowing an active raise to finish. In a duty they return at the entrance and resume following. In the field they regroup near the leader. A full party wipe still uses the duty reset.
* Run the isolated Release smoke suite with `XIV_ACTION_TEST_ONLY=1`. Its checks include navigation, both tank targets, healing, buffs, pets, level sync and job decisions. They do not measure average sustained DPS or prove that every dungeon is safe.
