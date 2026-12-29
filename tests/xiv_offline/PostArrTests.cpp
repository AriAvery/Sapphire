#include "TestSuites.h"

#include <Action/Action.h>
#include <Actor/BNpc.h>
#include <Actor/Player.h>
#include <Database/DatabaseDef.h>
#include <Exd/ExdData.h>
#include <Inventory/Item.h>
#include <Logging/Logger.h>
#include <Manager/EventMgr.h>
#include <Manager/MapMgr.h>
#include <Manager/TerritoryMgr.h>
#include <Notifications/PlayerEvents.h>
#include <Script/ScriptMgr.h>
#include <Service.h>
#include <StatusEffect/StatusEffect.h>
#include <Territory/QuestBattle.h>

using namespace Sapphire;
using namespace Sapphire::World;

namespace
{
  enum Input { Talk, Inspect, Range, TerritoryEntry, UseItem, Emote, Say, Hunt, Duty, Battle };

  struct Step
  {
    uint8_t sequence;
    uint32_t target; // Level layout, duty ID or territory ID
    Input input{ Talk };
    uint32_t argument{ 0 };
    std::vector< uint32_t > enemies;
  };

  struct Route
  {
    uint32_t id;
    uint16_t rewardScene;
    std::vector< Step > steps;
  };

  // 3.3 Level layouts in journal order. The client replaced the two guildhest
  // offers with 67097 and 67098. Active guildhest saves are tested separately.
  const Route story[] = {
    // The Price of Principles
    { 66711, 8, {
      { 0, 4497337 }, { 1, 4497361 }, { 1, 4497356 }, { 1, 4497357 }, { 1, 4309304 }, { 1, 4330030 },
      { 255, 4497327 } } },
    // Moving On
    { 66712, 6, {
      { 0, 4497337 }, { 1, 4497327 }, { 2, 4260832 }, { 3, 4499126 }, { 255, 4260832 } } },
    // Flowers for One
    { 66713, 11, {
      { 0, 4260832 }, { 1, 4258385 }, { 2, 4258213 }, { 2, 4258196 }, { 3, 4258062 },
      { 4, 4500971, Range, 0, { 4500980 } }, { 5, 4500963 }, { 255, 4497680 } } },
    // All Things in Time
    { 66714, 19, {
      { 0, 4497684 }, { 1, 4126060, Hunt, 3 }, { 2, 4504651, Inspect },
      { 3, 4504652, Inspect, 0, { 4504670 } }, { 4, 4497684 }, { 255, 4497337 } } },
    // The Resolute
    { 66715, 15, {
      { 0, 4497337 }, { 1, 4497328 }, { 2, 4264464 }, { 3, 4254171 }, { 4, 4264464 }, { 5, 4497328 },
      { 255, 4497337 } } },
    // Laying the Foundation
    { 66716, 3, {
      { 0, 4497337 }, { 255, 4264514 } } },
    // Better Late than Sever
    { 66717, 34, {
      { 0, 4264519 }, { 1, 4504675 }, { 2, 4504759 }, { 3, 4504772 }, { 3, 4504773 }, { 3, 4504804, Inspect },
      { 3, 4504805, Inspect }, { 3, 4504806, Inspect }, { 4, 4504818 }, { 255, 4264519 } } },
    // Rock-solid Protection
    { 66718, 6, {
      { 0, 4264514 }, { 1, 4253259 }, { 2, 9, Duty }, { 255, 4264514 } } },
    // Crate Go Kaboom
    { 66719, 9, {
      { 0, 4264516 }, { 1, 4500764, UseItem, 2001079 }, { 1, 4500766, UseItem, 2001079 },
      { 1, 4500770, UseItem, 2001079 }, { 255, 4264516 } } },
    // Welcome to Morbol Country
    { 67097, 3, {
      { 0, 4264514 }, { 1, 4295495, Hunt, 2 }, { 255, 4264514 } } },
    // Answering the Call
    { 67098, 3, {
      { 0, 4264514 }, { 1, 4295691, Hunt, 3 }, { 255, 4264514 } } },
    // You're Gonna Carry That
    { 66722, 14, {
      { 0, 4264514 }, { 1, 4497327 }, { 2, 4499173, Inspect }, { 2, 4499174, Inspect },
      { 2, 4499175, Inspect }, { 2, 4499176, Inspect }, { 255, 3985698 } } },
    // The Things We Do for Tea
    { 66723, 17, {
      { 0, 3985698 }, { 1, 4261408 }, { 2, 4261399 }, { 3, 4494864, Inspect, 0, { 4495061 } },
      { 3, 4494866, Inspect, 0, { 4495062 } }, { 3, 4494865, Inspect, 0, { 4495064 } },
      { 3, 4494867, Inspect, 0, { 4495065 } }, { 255, 3985698 } } },
    // It's Possibly a Primal
    { 66724, 4, {
      { 0, 3985698 }, { 1, 4497337 }, { 255, 1141151 } } },
    // Hail to the King, Kupo
    { 66725, 8, {
      { 0, 1141151 }, { 1, 3877984 }, { 255, 1170796 } } },
    // You Have Selected Regicide
    { 66726, 35, {
      { 0, 1170796 }, { 1, 4491746 }, { 2, 4500856, Range }, { 3, 4491855 },
      { 4, 4500863, Range, 0, { 4515416 } }, { 4, 4500869, Range, 0, { 4515569, 4515570, 4515571 } },
      { 4, 4500872, Range, 0, { 4515572 } }, { 4, 4500873, Range, 0, { 4515578, 4515579 } },
      { 4, 4500875, Range, 0, { 4515587, 4515588, 4515586 } },
      { 4, 4500877, Range, 0, { 4515582, 4515580, 4515581 } },
      { 4, 4550125, Inspect }, { 5, 4491865 }, { 6, 4516242, Inspect },
      { 7, 20011, Duty }, { 8, 152, TerritoryEntry }, { 255, 4307834 } } },
    // On the Properties of Primals
    { 66727, 8, {
      { 0, 4254719 }, { 1, 3877984 }, { 255, 4497337 } } },
    // The Gifted
    { 66728, 34, {
      { 0, 4497337 }, { 1, 4330030 }, { 2, 4502916, Range },
      { 3, 4502918, Range, 0, { 4502922, 4502923, 4502924 } }, { 4, 4502919, Range, 0, { 4502925 } },
      { 5, 4502920, Range, 0, { 4502927, 4502928 } },
      { 6, 4502921, Range, 0, { 4502929, 4502930, 4502931, 4502932 } }, { 7, 4504923 }, { 255, 4497337 } } },
    // Build on the Stone
    { 66729, 9, {
      { 0, 4497337 }, { 1, 4330030 }, { 2, 4505124 }, { 255, 4498513 } } },
    // Still Waters
    { 66881, 11, {
      { 0, 4498513 }, { 1, 4620020 }, { 2, 3629823 }, { 3, 4620020 }, { 4, 4620019 }, { 255, 4620221 } } },
    // A Final Temptation
    { 66882, 14, {
      { 0, 4620221 }, { 1, 3629823 }, { 2, 4620227, Inspect, 0, { 4620255, 4620256, 4620257, 4620258 } },
      { 3, 4620226 }, { 255, 3629823 } } },
    // The Mother of Exiles
    { 66883, 37, {
      { 0, 4620221 }, { 1, 4620866 }, { 2, 4663959, Range }, { 3, 4620867 }, { 4, 4620898 }, { 5, 3146810 },
      { 6, 3642870 }, { 6, 3642872 }, { 7, 3146810 }, { 8, 4620898 }, { 255, 4620632 } } },
    // Promises to Keep
    { 66884, 35, {
      { 0, 4620632 }, { 1, 4620906 }, { 2, 4620907 }, { 3, 3958293 }, { 4, 4620908 },
      { 5, 4620908, Emote, 23 }, { 6, 4620911, Talk, 0, { 4630002, 4630003, 4630004 } }, { 7, 4620911 },
      { 8, 4620908 }, { 9, 3958293 }, { 255, 4620907 } } },
    // A Small-scale Operation
    { 66885, 19, {
      { 0, 4620907 }, { 1, 4622192 }, { 2, 4622239, Inspect }, { 3, 4622192 }, { 4, 4622240, Inspect },
      { 4, 4622241, Inspect }, { 4, 4622242, Inspect }, { 4, 4622243, Inspect }, { 255, 4622192 } } },
    // Yugiri's Game
    { 66886, 8, {
      { 0, 4622192 }, { 1, 4622194 }, { 2, 4622262 }, { 2, 4622270 }, { 2, 4622273 }, { 255, 4622192 } } },
    // If Wishes Were Horsebirds
    { 66887, 18, {
      { 0, 4622192 }, { 1, 4077462 }, { 2, 4622298, UseItem, 2001208 }, { 3, 4622298 }, { 4, 4622201 },
      { 5, 4622192 }, { 255, 4622302 } } },
    // Why We Adventure
    { 66888, 26, {
      { 0, 4622302 }, { 1, 4622201 }, { 2, 4622363, Inspect, 0, { 4622373 } }, { 3, 4622378 },
      { 255, 4620907 } } },
    // All Due Respect
    { 66889, 12, {
      { 0, 4620907 }, { 1, 4264514 }, { 2, 4622457 }, { 255, 4619779 } } },
    // Full Belly, Happy Heart
    { 66890, 19, {
      { 0, 4619788 }, { 1, 4619793 }, { 2, 4622485, Inspect }, { 2, 4622486, Inspect }, { 3, 4506687 },
      { 4, 4622489, Inspect }, { 4, 4622491, Inspect }, { 4, 4622492, Inspect }, { 255, 4622496 } } },
    // Writhing in the Dark
    { 66891, 44, {
      { 0, 4622496 }, { 1, 4622518, UseItem, 2001212, { 4622527, 4622528 } },
      { 1, 4622519, UseItem, 2001212, { 4622530, 4622531 } },
      { 1, 4622520, UseItem, 2001212, { 4622533, 4622534 } }, { 1, 4622521, UseItem, 2001212, { 4622536 } },
      { 1, 4622522, UseItem, 2001212, { 4622537 } }, { 1, 4622523, UseItem, 2001212, { 4622538, 4622539 } },
      { 2, 4622517 }, { 255, 4619800 } } },
    // The Sea Rises
    { 66892, 5, {
      { 0, 4635213 }, { 1, 4087076 }, { 255, 4266613 } } },
    // Fireworks and Fish Don't Mix
    { 66893, 24, {
      { 0, 4266613 }, { 1, 4268679 }, { 2, 4628542, UseItem, 2001213, { 4628560 } },
      { 2, 4628546, UseItem, 2001213 }, { 2, 4628541, UseItem, 2001213, { 4628559 } },
      { 2, 4628545, UseItem, 2001213, { 4628566 } }, { 2, 4628548, UseItem, 2001213, { 4628567, 4628568 } },
      { 255, 4266613 } } },
    // Scouts in Distress
    { 66894, 17, {
      { 0, 4266613 }, { 1, 4628572, UseItem, 2001214 },
      { 2, 4628585, Range, 0, { 4628586, 4628587, 4628588 } }, { 3, 4628578 }, { 3, 4628579 },
      { 255, 4266613 } } },
    // The Gift of Eternity
    { 66895, 50, {
      { 0, 4266613 }, { 1, 4628666, Range, 0, { 4628675, 4628676 } },
      { 1, 4628667, Range, 0, { 4628678, 4628679 } },
      { 2, 4628668, Range, 0, { 4628680, 4628681, 4628682, 4628683 } },
      { 2, 4628669, Range, 0, { 4628684, 4628685, 4628687, 4628688 } },
      { 3, 4628672, Range, 0, { 4628692, 4628693, 4628694 } }, { 4, 4628697 }, { 255, 4629167 } } },
    // Into the Heart of the Whorl
    { 66896, 21, {
      { 0, 4629167 }, { 1, 4087076 }, { 2, 4628786 }, { 3, 4629227 }, { 255, 4629181 } } },
    // Lord of the Whorl
    { 66897, 15, {
      { 0, 4629181 }, { 1, 20017, Duty }, { 255, 4087076 } } },
    // When Yugiri Met the Fraternity
    { 66898, 3, {
      { 0, 4054953 }, { 255, 4629228 } } },
    // Through the Maelstrom
    { 66899, 5, {
      { 0, 4629231 }, { 255, 4619818 } } },
    // The Great Divide
    { 66978, 7, {
      { 0, 4619818 }, { 1, 4841537 }, { 255, 4620907 } } },
    // Desperate Times
    { 66979, 16, {
      { 0, 4620907 }, { 1, 4620906 }, { 2, 4101490 }, { 3, 2464927 }, { 3, 3955852 }, { 4, 4264496 },
      { 5, 4841545 }, { 255, 4841545, Emote, 35 } } },
    // Shock and Awe
    { 66980, 28, {
      { 0, 4841545 },
      { 1, 4841623, Talk, 0, { 4841637, 4841638, 4841640, 4841641, 4841642, 4841643, 4841644 } },
      { 2, 4841623 }, { 3, 4841545 }, { 4, 4841645 }, { 255, 4101490 } } },
    // Reap the Whirlwind
    { 66981, 9, {
      { 0, 4101490 }, { 1, 2654303 }, { 2, 4852223 }, { 3, 4867589 }, { 255, 4101490 } } },
    // Revolution
    { 66982, 2, {
      { 0, 4101490 }, { 255, 2621121 } } },
    // Stories We Tell
    { 66983, 2, {
      { 0, 4852225 }, { 255, 4619818 } } },
    // Lord of Levin
    { 66984, 14, {
      { 0, 4619818 }, { 1, 1141151 }, { 2, 3877984 }, { 255, 4841613 } } },
    // A Sylphlands Sting
    { 66985, 46, {
      { 0, 4841613 }, { 1, 4867982, UseItem, 2001310 }, { 1, 4867983, UseItem, 2001310 },
      { 1, 4867984, UseItem, 2001310 }, { 2, 4867986 }, { 3, 4867981 }, { 4, 4867981 },
      { 5, 4867991, UseItem, 2001311 }, { 6, 4867985 }, { 255, 4867982 } } },
    // Scattered Scions
    { 66986, 36, {
      { 0, 4867982 }, { 1, 4868002, Talk, 0, { 4868005 } }, { 2, 4868002 }, { 3, 4868003 },
      { 4, 4868001, UseItem, 2001312, { 4868006 } }, { 4, 4868002, UseItem, 2001312, { 4868007 } },
      { 5, 4868003 }, { 6, 4868010 }, { 7, 4868009, UseItem, 2001312, { 4868012 } },
      { 7, 4868010, UseItem, 2001312 }, { 255, 4868010 } } },
    // True to Form
    { 66987, 35, {
      { 0, 4868010 }, { 1, 4868017 }, { 2, 4868016 }, { 3, 4868017, UseItem, 2001313 },
      { 4, 4868023, Range, 0, { 4868024 } }, { 5, 4868021 }, { 255, 4841604 } } },
    // Levin an Impression
    { 66988, 12, {
      { 0, 4841604 }, { 1, 4841610, Range }, { 2, 20022, Duty }, { 3, 152, TerritoryEntry }, { 255, 4841613 } } },
    // What Little Gods Are Made Of
    { 66989, 13, {
      { 0, 4841613 }, { 1, 3877984 }, { 2, 4867337 }, { 255, 4725177 } } },
    // A Hard Hapalit to Break
    { 66990, 15, {
      { 0, 4725177 }, { 1, 4264514 }, { 2, 4867451, Range, 0, { 4867448 } }, { 3, 4867446 },
      { 4, 4867446, Emote, 17 }, { 255, 4264514 } } },
    // Picking Up the Sledge
    { 66991, 37, {
      { 0, 4264514 }, { 1, 4867505 }, { 2, 1673112 }, { 3, 4867487, Emote, 12 }, { 4, 4867488, Inspect },
      { 5, 4725225 }, { 6, 4867469, Say }, { 7, 4867472, Range, 0, { 4867473 } }, { 8, 4867470 },
      { 255, 4867505 } } },
    // Guardian of Eorzea
    { 66992, 11, {
      { 0, 4867505 }, { 1, 4725231 }, { 2, 4759661, Battle, 89 }, { 255, 4853161 } } },
    // Recruiting the Realm
    { 66993, 38, {
      { 0, 4853161 }, { 1, 4867564 }, { 2, 4867562 }, { 2, 4102426 }, { 2, 4055708 }, { 2, 1904987 },
      { 2, 1673111 }, { 3, 4867563 }, { 4, 4867572 }, { 5, 4867579 }, { 5, 4867576 }, { 5, 1141267 },
      { 5, 4258824 }, { 6, 4867571 }, { 7, 4867567 }, { 8, 4867584 }, { 8, 4867585 }, { 8, 3862196 },
      { 8, 2654303 }, { 8, 2682191 }, { 9, 4867567 }, { 255, 4853161 } } },
    // Heretical Harassment
    { 66994, 4, {
      { 0, 4725177 }, { 1, 4264514 }, { 255, 4261335 } } },
    // When the Cold Sets In
    { 66995, 51, {
      { 0, 4261335 }, { 1, 4261568 }, { 2, 4867875 }, { 3, 4867918, Range, 0, { 4867904, 4867905 } },
      { 4, 4867906 }, { 5, 4867906 }, { 6, 4261568 }, { 7, 4261335 }, { 255, 4264514 } } },
    // Brave New Companions
    { 66996, 40, {
      { 0, 4264514 }, { 1, 4725669 }, { 2, 4867622 }, { 2, 4867623 }, { 2, 4867624 }, { 2, 4867625 },
      { 2, 4867626 }, { 2, 4867627 }, { 2, 4867628 }, { 2, 4867629 }, { 3, 4853161 }, { 255, 4725177 } } },
    // Traitor in the Midst
    { 65588, 9, {
      { 0, 4725177 }, { 1, 5033980 }, { 2, 5041518 }, { 255, 4620906 } } },
    // Back and Fourth
    { 65589, 40, {
      { 0, 5046210 }, { 1, 5033980 }, { 2, 5045511 }, { 3, 5045803, Range, 0, { 5045805, 5045806, 5045807 } },
      { 4, 5045922, Range, 0, { 5045957, 5045960, 5045961 } },
      { 4, 5046024, Range, 0, { 5046029, 5046030, 5046031 } },
      { 4, 5046034, Range, 0, { 5046037, 5046039, 5046040, 5046042, 5046043 } }, { 5, 5404448 },
      { 255, 5033980 } } },
    // Coming to Terms
    { 65590, 8, {
      { 0, 5033980 }, { 1, 4725177 }, { 2, 4261335 }, { 255, 5419594 } } },
    // The Intercession of Saints
    { 65593, 27, {
      { 0, 5032850 }, { 1, 4261335 }, { 2, 5032836 }, { 3, 5032852 }, { 255, 5032467 } } },
    // Strength in Unity
    { 65598, 4, {
      { 0, 5032467 }, { 255, 4261568 } } },
    // Dark Words, Dark Deeds
    { 65605, 25, {
      { 0, 4261568 }, { 1, 5033626, Inspect }, { 2, 5033627, Inspect }, { 3, 5033628, Inspect },
      { 4, 5033631, Inspect }, { 255, 4261568 } } },
    // First Blood
    { 65610, 22, {
      { 0, 4261568 }, { 1, 5099943, Range, 0, { 5034793, 5034794, 5034795, 5034803, 5034804 } },
      { 2, 5391928, Inspect }, { 255, 4261568 } } },
    // The Path of the Righteous
    { 65611, 27, {
      { 0, 4261568 }, { 1, 5036005 }, { 2, 5036018 }, { 3, 5041719 }, { 4, 27, Duty }, { 5, 155, TerritoryEntry },
      { 255, 5036018 } } },
    // For the Greater Good
    { 65613, 41, {
      { 0, 5036018 }, { 1, 5036019 }, { 2, 5040252 }, { 3, 5040259, Inspect }, { 4, 5040285 },
      { 5, 5040702, Range, 0, { 5040708, 5040710 } }, { 6, 5040289 }, { 7, 5040290 }, { 255, 5040743 } } },
    // Tendrils of Intrigue
    { 65614, 11, {
      { 0, 5040743 }, { 1, 5040743 }, { 2, 4867572 }, { 3, 3854439 }, { 4, 4867572 }, { 255, 5054069 } } },
    // Chasing Ivy
    { 65615, 20, {
      { 0, 5054069 }, { 1, 5098068 }, { 2, 5098073 }, { 3, 5098082 }, { 4, 5098073 }, { 5, 5098086 },
      { 5, 5098090 }, { 5, 5098101 }, { 5, 5098102 }, { 255, 5098068 } } },
    // Doman Connection
    { 65616, 16, {
      { 0, 5098068 }, { 1, 5098215 }, { 2, 5098969 }, { 3, 5099945, Range, 0, { 5099974, 5099975, 5099976 } },
      { 255, 5099977 } } },
    // In Flagrante Delicto
    { 65617, 30, {
      { 0, 5099977 }, { 1, 5098572 }, { 2, 5098842 }, { 3, 5098850 }, { 255, 5034809 } } },
    // A Simple Plan
    { 65618, 16, {
      { 0, 5034809 }, { 1, 5035253, Inspect }, { 2, 5035260 }, { 255, 5034809 } } },
    // The Instruments of Our Deliverance
    { 65620, 13, {
      { 0, 4725177 }, { 1, 5036018 }, { 2, 5036018 }, { 3, 5041719 }, { 4, 20024, Duty },
      { 5, 155, TerritoryEntry }, { 255, 5036060 } } },
    // The Road Less Traveled
    { 65622, 9, {
      { 0, 5036060 }, { 1, 5033541 }, { 2, 4261335 }, { 255, 5419594 } } },
    // Eyes Unclouded
    { 65623, 3, {
      { 0, 5032850 }, { 255, 4725177 } } },
    // The Reason Roaille
    { 65624, 11, {
      { 0, 4725177 }, { 1, 5041832 }, { 2, 5110417 }, { 3, 5041818, Battle, 101 }, { 255, 5041822 } } },
    // Let Us Cling Together
    { 65625, 4, {
      { 0, 5041822 }, { 255, 4725177 } } },
    // Good Intentions
    { 65899, 6, {
      { 0, 4725177 }, { 1, 5580789 }, { 255, 5572612 } } },
    // Bait and Switch
    { 65900, 12, {
      { 0, 5572612 }, { 1, 5580511 }, { 2, 5580512, Talk, 0, { 5589283, 5589284, 5589285, 5589286 } },
      { 3, 5581446, Inspect }, { 255, 5580513 } } },
    // Best Laid Schemes
    { 65901, 16, {
      { 0, 5580513 }, { 1, 5581649, Inspect }, { 2, 5578497 }, { 3, 5578355 }, { 255, 5579029 } } },
    // The Rising Chorus
    { 65902, 32, {
      { 0, 5579029 }, { 1, 4725177 }, { 2, 5572581 }, { 3, 32, Duty }, { 4, 156, TerritoryEntry }, { 5, 5572581 },
      { 6, 5578855 }, { 255, 5578527 } } },
    // Aether on Demand
    { 65903, 48, {
      { 0, 5578527 }, { 1, 5579028 }, { 2, 5578923 }, { 3, 5578527 }, { 4, 5579548 }, { 5, 5579049, Inspect },
      { 5, 5579050, Inspect }, { 5, 5579051, Inspect }, { 5, 5579052, Inspect }, { 255, 4269938 } } },
    // On the Counteroffensive
    { 65904, 37, {
      { 0, 4269938 }, { 1, 5580234 }, { 2, 5579277 }, { 3, 5584274, Range, 0, { 5589314, 5589315, 5589318 } },
      { 4, 5584276, Range, 0, { 5589325, 5589332, 5654263 } }, { 5, 5580254 }, { 255, 4269938 } } },
    // An Uninvited Ascian
    { 65905, 18, {
      { 0, 4269938 }, { 1, 5579267 }, { 2, 351, TerritoryEntry }, { 3, 20029, Duty }, { 4, 351, TerritoryEntry },
      { 255, 5580856 } } },
    // In Memory of Moenbryda
    { 65965, 13, {
      { 0, 5580856 }, { 1, 5580959, Inspect }, { 255, 5579058 } } },
    // Mask of Grief
    { 65906, 9, {
      { 0, 5579058 }, { 1, 5579070 }, { 2, 4374262 }, { 3, 5580361 }, { 255, 5580378 } } },
    // Defenders for Ishgard
    { 65907, 13, {
      { 0, 5580378 }, { 1, 5581611 }, { 2, 5581665 }, { 2, 5581666 }, { 2, 5581669 }, { 2, 5581670 },
      { 255, 5581661 } } },
    // The Wyrm's Roar
    { 65908, 8, {
      { 0, 5581661 }, { 1, 4261335 }, { 2, 5038560 }, { 255, 5606903 } } },
    // Committed to the Cause
    { 65909, 3, {
      { 0, 5606903 }, { 255, 5579055 } } },
    // Volunteer Dragonslayers
    { 65927, 21, {
      { 0, 5579055 }, { 1, 5579079 }, { 2, 4264514 }, { 3, 5607074 }, { 4, 5607080 }, { 4, 5607081 },
      { 4, 5607083 }, { 4, 5607084 }, { 255, 5607157 } } },
    // An Allied Perspective
    { 65954, 52, {
      { 0, 5607157 }, { 1, 4852225 }, { 2, 4852225 }, { 3, 4262396 },
      { 4, 5607357, Range, 0, { 5607264, 5607265, 5607266, 5607269, 5607271, 5607272 } },
      { 5, 5607356, Range, 0, { 5607212, 5607213, 5607214, 5607215, 5607216, 5607217 } }, { 255, 4262396 } } },
    // The Steps of Faith
    { 65955, 8, {
      { 0, 4262396 }, { 1, 20028, Duty }, { 2, 155, TerritoryEntry }, { 3, 5607325 }, { 255, 5579058 } } },
    // Administrative Decision
    { 65956, 7, {
      { 0, 5579058 }, { 1, 5607483, Inspect }, { 2, 5607515 }, { 3, 5607484 }, { 255, 4725177 } } },
    // An Unexpected Ambition
    { 65957, 10, {
      { 0, 5579058 }, { 1, 5583441 }, { 2, 2470123 }, { 3, 5583562, Inspect }, { 4, 5584030 },
      { 255, 2470123 } } },
    // Ancient Ways, Timeless Wants
    { 65958, 11, {
      { 0, 5583524 }, { 1, 5584440 }, { 2, 5584457 }, { 3, 5584487, Inspect, 0, { 5584488 } }, { 4, 5584457 },
      { 255, 5579058 } } },
    // Where We Are Needed
    { 65959, 42, {
      { 0, 5579058 }, { 1, 5607560 }, { 2, 5607522 }, { 3, 5607523 },
      { 4, 5607524, Inspect, 0, { 5607525, 5607526, 5607527 } }, { 5, 5607523 }, { 6, 5607528 },
      { 7, 5607529, Inspect, 0, { 5607530, 5607531, 5607534 } }, { 8, 5607528 }, { 9, 5607535 },
      { 10, 5607536, Inspect, 0, { 5607537, 5607538, 5607540, 5607541, 5607542 } }, { 11, 5607535 },
      { 255, 5607522 } } },
    // The Least Among Us
    { 65960, 6, {
      { 0, 5607522 }, { 1, 5607545 }, { 2, 5607547, Inspect }, { 255, 5579058 } } },
    // A Time to Every Purpose
    { 65961, 3, {
      { 0, 5579058 }, { 255, 5608162 } } },
    // Come, but Not Gone
    { 65962, 20, {
      { 0, 5608162 }, { 1, 3146810 }, { 2, 5608173, Inspect }, { 3, 5608174, Inspect },
      { 4, 5572886, Inspect }, { 255, 3146810 } } },
    // The Parting Glass
    { 65963, 10, {
      { 0, 3146810 }, { 1, 5608170 }, { 2, 5608517 }, { 255, 4261335 } } },
    // Before the Dawn
    { 65964, 4, {
      { 0, 4261335 }, { 255, 5419594 } } },
  };
  static_assert( std::size( story ) == 100 );
}

static bool runPostArr()
{
  auto& exd = Common::Service< Data::ExdData >::ref();
  auto& events = Common::Service< Manager::EventMgr >::ref();
  auto& scripts = Common::Service< Scripting::ScriptMgr >::ref();
  auto& maps = Common::Service< Manager::MapMgr >::ref();
  auto& zones = Common::Service< Manager::TerritoryMgr >::ref();

  auto character = []( uint32_t id ) {
    auto p = Entity::make_Player();
    p->setId( id );
    p->initInventory();
    p->updateContainer( Common::Currency, 0, make_Item( 1, 1 ) );
    p->setClassJob( Common::ClassJob::Lancer );
    p->setLevel( 50 );
    p->setHp( 100 );
    p->setLoadingComplete( true );
    return p;
  };
  auto player = character( 0x10000a50 );
  auto journal = character( 0x10000a53 );
  auto& p = *player;
  if( p.getCharacterId() )
    return false;
  auto& duties = p.getDutyProgress();
  auto reload = [&]() {
    auto restored = character( 0x10000a52 );
    restored->getQuestCompleteFlags() = p.getQuestCompleteFlags();
    auto& saved = restored->getDutyProgress();
    saved.load( { duties.unlocks().begin(), duties.unlocks().end() }, { duties.clears().begin(), duties.clears().end() } );
    saved.restore( *restored );
    return restored;
  };
  auto available = [&]( uint32_t id ) {
    auto row = exd.getRow< Excel::Quest >( id );
    return row && maps.canAcceptQuest( p, id, row->data() );
  };
  auto refused = [&]( uint32_t id, uint32_t layout ) {
    events.eventStart( p, layout, id, Event::EventHandler::Talk, 0, 0 );
    const bool handled = scripts.onTalk( p, layout, id );
    events.checkEvent( p, id );
    return !handled && !p.getEvent( id ) && !p.hasQuest( id );
  };
  if( available( 66711 ) || !refused( 66711, 4497337 ) )
    return false;
  p.updateQuestsCompleted( 66060 ); // The Ultimate Weapon

  unsigned cleared = 0, steps = 0, kills = 0, scenes = 0;
  auto run = [&]( Entity::Player& actor, const Route& route, bool legacy ) {
    const auto id = route.id;
    auto row = exd.getRow< Excel::Quest >( id );
    auto& progress = actor.getDutyProgress();
    auto seq = [&]() -> int {
      auto index = actor.getQuestIndex( id );
      return index < 0 ? 0 : actor.getQuestByIndex( index ).getSeq();
    };
    for( const auto& step : route.steps )
    {
      const auto target = step.target;
      auto fail = [&]( int line ) {
        Logger::error( "Post-ARR quest {} expected seq {} at {}, got seq {} (line {})",
                       id, step.sequence, target, seq(), line );
        return false;
      };
      if( !row || seq() != step.sequence || actor.isQuestCompleted( id ) )
        return fail( __LINE__ );
      ++steps;
      if( step.input == Duty )
      {
        if( !progress.isUnlocked( target ) || !progress.complete( actor, target ) )
          return fail( __LINE__ );
        ++cleared;
        continue;
      }
      if( step.input == Hunt )
      {
        auto area = zones.findOrCreateTerritoryByTypeId( id == 66714 ? 139 : 156 );
        if( !area )
          return fail( __LINE__ );
        actor.setTerritoryId( area->getGuId() );
        actor.setTerritoryTypeId( area->getTerritoryTypeId() );
        auto enemy = area->getActiveBNpcByLayoutId( target );
        if( !enemy )
          enemy = area->createBNpcFromLayoutIdNoPush( target, 0, Common::BNpcType::Enemy );
        if( !enemy || enemy->getTriggerOwnerId() )
          return fail( __LINE__ );
        for( unsigned n = 0; n < step.argument; ++n )
        {
          if( seq() != step.sequence )
            return fail( __LINE__ );
          scripts.onBNpcKill( { actor, *enemy } );
          ++kills;
        }
        continue;
      }
      const bool entry = step.input == TerritoryEntry;
      auto point = entry ? nullptr : exd.getRow< Excel::Level >( target );
      if( !entry && !point )
        return fail( __LINE__ );
      const auto zone = entry ? target : point->data().TerritoryType;
      auto area = zones.findOrCreateTerritoryByTypeId( zone );
      if( !area )
        return fail( __LINE__ );
      actor.setTerritoryId( area->getGuId() );
      actor.setTerritoryTypeId( zone );
      if( point )
        actor.setPos( { point->data().TransX, point->data().TransY, point->data().TransZ }, false );
      using Handler = Event::EventHandler;
      auto start = [&]( Handler::EventType type ) {
        events.eventStart( actor, target, id, type, 0, 0 );
      };
      if( id == 66985 && step.sequence == 5 )
      {
        auto refresh = [&]( uint32_t layout, uint16_t scene ) {
          events.eventStart( actor, layout, id, Handler::Talk, 0, 0 );
          scripts.onTalk( actor, layout, id );
          auto event = actor.getEvent( id );
          if( !event || !event->acceptsReturn( scene ) )
            return false;
          events.handleReturnEventScene( actor, id, scene, 0, 0, {} );
          return seq() == 5 && !actor.getEvent( id );
        };
        auto effect = actor.getStatusEffectById( 416 );
        if( !effect || effect->getDuration() != 35000 )
          return fail( __LINE__ );
        actor.removeSingleStatusEffectById( 416 );
        start( Handler::ActionResult );
        scripts.onEventItem( actor, step.argument, id, target );
        events.checkEvent( actor, id );
        if( actor.getEvent( id ) || !refresh( 4867989, 40 ) || actor.hasStatusEffect( 416 ) ||
            !refresh( 4867981, 35 ) || !actor.hasStatusEffect( 416 ) )
          return fail( __LINE__ );
        effect = actor.getStatusEffectById( 416 );
        if( effect->getDuration() != 35000 || !refresh( 4867989, 40 ) || !actor.hasStatusEffect( 416 ) ||
            actor.getStatusEffectById( 416 ) == effect || actor.getStatusEffectById( 416 )->getDuration() != 35000 )
          return fail( __LINE__ );
      }
      if( step.input == UseItem )
      {
        const auto client = actor.getQuestByIndex( actor.getQuestIndex( id ) ).getClientQuestData();
        const auto quantity = id == 66891 ? client.b.UI8DL : id == 66893 ? client.b.UI8DH :
                              id == 66719 || id == 66986 ? client.b.UI8BL : client.b.UI8BH;
        if( !quantity )
          return fail( __LINE__ );
        // Clicking the target offers the key item. Only its actual use counts.
        auto before = actor.getQuestByIndex( actor.getQuestIndex( id ) );
        start( Handler::Talk );
        scripts.onTalk( actor, target, id );
        auto prompt = actor.getEvent( id );
        if( !prompt || !prompt->acceptsReturn( prompt->getSceneId() ) || actor.getCurrentAction() )
          return fail( __LINE__ );
        events.handleReturnEventScene( actor, id, prompt->getSceneId(), 0, 0, {} );
        ++scenes;
        if( actor.getEvent( id ) || seq() != step.sequence || before != actor.getQuestByIndex( actor.getQuestIndex( id ) ) )
          return fail( __LINE__ );
      }
      if( id == 65963 && step.sequence == 1 )
      {
        start( Handler::Talk );
        scripts.onTalk( actor, target, id );
        events.handleReturnEventScene( actor, id, 2, 0, 0, {} );
        if( !actor.getEvent( id ) || !actor.getEvent( id )->acceptsReturn( 3 ) )
          return fail( __LINE__ );
        events.handleReturnEventScene( actor, id, 3, Common::EVENT_SCENE_ERROR_USER_CANCEL, 0, {} );
        if( actor.getEvent( id ) || seq() != 1 )
          return fail( __LINE__ );
      }
      if( id == 66726 && step.sequence == 4 )
      {
        const auto client = actor.getQuestByIndex( actor.getQuestIndex( id ) ).getClientQuestData();
        if( client.b.UI8AL || ( client.a.BitFlag8 & 0x80 ) )
          return fail( __LINE__ );
        if( target == 4500863 )
        {
          // On a separate copy of the active quest, reach the ward without
          // receiving any guard-only ranges. The main run fights all six.
          auto visitor = character( 0x10000a54 );
          visitor->getQuestByIndex( 0 ) = actor.getQuestByIndex( actor.getQuestIndex( id ) );
          auto ward = exd.getRow< Excel::Level >( 4550125 );
          if( !ward || ward->data().TerritoryType != zone )
            return fail( __LINE__ );
          visitor->setTerritoryId( area->getGuId() );
          visitor->setTerritoryTypeId( zone );
          visitor->setPos( { ward->data().TransX, ward->data().TransY, ward->data().TransZ }, false );
          events.eventStart( *visitor, 4550125, id, Handler::Talk, 0, 0 );
          if( !scripts.onTalk( *visitor, 4550125, id ) || !visitor->getCurrentAction() )
            return fail( __LINE__ );
          auto interact = visitor->getCurrentAction();
          interact->execute();
          visitor->setCurrentAction( nullptr );
          events.checkEvent( *visitor, id );
          if( visitor->getEvent( id ) || visitor->getQuestByIndex( 0 ).getSeq() != 5 )
            return fail( __LINE__ );
        }
      }
      if( id == 66717 && target == 4504805 )
      {
        const auto client = actor.getQuestByIndex( actor.getQuestIndex( id ) ).getClientQuestData();
        if( client.b.UI8BH != 2 || client.b.UI8BL != 1 )
          return fail( __LINE__ );
      }
      if( !step.sequence )
      {
        if( maps.questOfferState( actor, id, point->data().BaseId, row->data() ) != Handler::QuestAvailability::Available )
          return fail( __LINE__ );
        start( Handler::Talk );
        if( !scripts.onTalk( actor, target, id ) || !actor.getEvent( id ) || !actor.getEvent( id )->acceptsReturn( 0 ) )
          return fail( __LINE__ );
        events.handleReturnEventScene( actor, id, 0, 0, 1, { 0 } );
        if( actor.hasQuest( id ) || actor.getEvent( id ) )
          return fail( __LINE__ );
      }
      if( id == 66711 && step.sequence == 255 )
      {
        // Gear would otherwise bypass full bags through the armoury chest.
        actor.setConfigFlags( 0 );
        const auto choice = row->data().Reward.OptionalItem[ 0 ];
        if( !choice )
          return fail( __LINE__ );
        for( auto bag : { Common::Bag0, Common::Bag1, Common::Bag2, Common::Bag3 } )
          for( uint16_t slot = 0; slot < 25; ++slot )
            actor.updateContainer( bag, slot, make_Item( 4551, 1 ) );
        start( Handler::Talk );
        if( !scripts.onTalk( actor, target, id ) || !actor.getEvent( id ) || !actor.getEvent( id )->acceptsReturn( 8 ) )
          return fail( __LINE__ );
        events.handleReturnEventScene( actor, id, 8, 0, 2, { 1, choice } );
        if( actor.getEvent( id ) || seq() != 255 || actor.isQuestCompleted( id ) ||
            !actor.getSlotsOfItemsInInventory( choice ).empty() )
          return fail( __LINE__ );
        for( auto bag : { Common::Bag0, Common::Bag1, Common::Bag2, Common::Bag3 } )
          for( uint16_t slot = 0; slot < 25; ++slot )
            actor.updateContainer( bag, slot, nullptr );
      }
      switch( step.input )
      {
        case Range:
          events.eventStart( actor, actor.getId(), id, Handler::WithinRange, target, 0 );
          scripts.onWithinRange( actor, id, target, 0, 0, 0 );
          break;
        case TerritoryEntry:
          start( Handler::EnterTerritory );
          scripts.onEnterTerritory( actor, id, 0, 0 );
          break;
        case UseItem:
          start( Handler::ActionResult );
          scripts.onEventItem( actor, step.argument, id, target );
          break;
        case Emote:
          start( Handler::Emote );
          scripts.onEmote( actor, target, id, static_cast< uint8_t >( step.argument ) );
          break;
        case Say:
          start( Handler::Say );
          scripts.onSay( actor, target, id, 1 );
          events.checkEvent( actor, id );
          if( actor.getEvent( id ) || seq() != step.sequence )
            return fail( __LINE__ );
          start( Handler::Say );
          scripts.onSay( actor, target, id, 0 );
          break;
        default:
          start( Handler::Talk );
          if( !scripts.onTalk( actor, target, id ) )
            return fail( __LINE__ );
          break;
      }
      auto action = actor.getCurrentAction();
      if( step.input == Inspect && !action )
        return fail( __LINE__ );
      if( action )
      {
        action->execute();
        actor.setCurrentAction( nullptr );
      }
      events.checkEvent( actor, id );
      bool rewarded = false;
      std::vector< uint16_t > played;
      while( auto event = actor.getEvent( id ) )
      {
        auto scene = event->getSceneId();
        if( played.size() >= 10 || !event->acceptsReturn( scene ) )
          return fail( __LINE__ );
        played.push_back( scene );
        ++scenes;
        rewarded |= scene == route.rewardScene;
        const auto choice = rewarded ? row->data().Reward.OptionalItem[ 0 ] : 0u;
        // These YesNo scenes cancel the event on refusal and return no
        // values on success. A synthetic affirmative would mask a stuck quest.
        if( ( id == 65614 && scene == 6 ) || ( id == 65963 && scene == 3 ) ||
            ( id == 65590 && scene == 7 ) || ( id == 65622 && scene == 8 ) )
          events.handleReturnEventScene( actor, id, scene, 0, 0, {} );
        else
          events.handleReturnEventScene( actor, id, scene, 0, 2, { 1, choice } );
      }
      // Check the persisted slot immediately. An in-memory journal can
      // advance even when the previous quest still owns that database row.
      if( !step.sequence && ( !journal->loadActiveQuests() || !journal->hasQuest( id ) ||
                              journal->getQuestIndex( id ) != actor.getQuestIndex( id ) ) )
        return fail( __LINE__ );
      if( id == 66985 && step.sequence == 5 && ( actor.hasStatusEffect( 416 ) || played != std::vector< uint16_t >{ 34 } ) )
        return fail( __LINE__ );
      if( id == 65963 && step.sequence == 1 && played != std::vector< uint16_t >{ 2, 3, 4 } )
        return fail( __LINE__ );
      if( step.sequence == 255 )
      {
        for( auto [ quest, finale ] : { std::pair{ 66982, 3 }, { 66989, 14 }, { 66996, 41 }, { 65624, 12 },
                                       { 65625, 5 }, { 65965, 14 }, { 65964, 5 } } )
          if( id == quest && ( played.size() < 2 || played[ played.size() - 2 ] != route.rewardScene ||
                               played.back() != finale ) )
            return fail( __LINE__ );
      }
      if( step.input == Battle )
      {
        // Combat, wipe and retry are covered by testQuestBattles. Exercise
        // the actual quest battle completion callback on this same journal.
        if( played.empty() || seq() != step.sequence )
          return fail( __LINE__ );
        auto instance = zones.createQuestBattle( id, step.argument );
        auto battle = instance ? instance->getAsQuestBattle() : nullptr;
        if( !battle || !scripts.onDutyComplete( *battle, actor ) )
          return fail( __LINE__ );
      }
      for( auto layout : step.enemies )
      {
        auto enemy = area->getActiveBNpcByLayoutIdAndTriggerOwner( layout, actor.getId() );
        if( !enemy || seq() != step.sequence )
          return fail( __LINE__ );
        scripts.onBNpcKill( { actor, *enemy } );
        enemy->hateListClear();
        area->removeActor( enemy );
        ++kills;
        if( id == 66891 && layout == 4622538 )
        {
          // One of the last pair is still alive. The kill is stored in bit
          // 17 and the journal projects it into a separate counter.
          const auto slot = actor.getQuestIndex( id );
          if( slot < 0 || seq() != 1 )
            return fail( __LINE__ );
          auto saved = actor.getQuestByIndex( slot );
          const auto client = saved.getClientQuestData();
          if( !saved.getBitFlag24( 1 ) || saved.getBitFlag24( 2 ) || client.b.UI8CL != 1 ||
              client.b.UI8AH != 5 || client.b.UI8DL != 1 )
            return fail( __LINE__ );
          auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
          actor.updateDbAllQuests();
          db.waitForWrites();
          if( !actor.loadActiveQuests() || actor.getQuestByIndex( slot ) != saved )
            return fail( __LINE__ );
          Logger::info( "Post-ARR active quest restored from database with partial ambush progress" );
        }
      }
      if( step.sequence == 255 && ( !rewarded || !actor.isQuestCompleted( id ) || actor.hasQuest( id ) ) )
        return fail( __LINE__ );
      if( id == 66711 && step.sequence == 255 )
      {
        const auto choice = row->data().Reward.OptionalItem[ 0 ];
        events.handleReturnEventScene( actor, id, 8, 0, 2, { 1, choice } );
        if( actor.getSlotsOfItemsInInventory( choice ).size() != 1 )
          return fail( __LINE__ );
      }
    }
    if( !actor.isQuestCompleted( id ) || ( !legacy && available( id ) ) )
      return false;
    Tests::recordCoverage( id, Tests::Coverage::Interaction );
    Logger::info( "Post-ARR completed {} {}", id, row->getString( row->data().Text.Name ) );
    return true;
  };

  for( const auto& quest : story )
  {
    if( ( quest.id == 66719 && ( available( 67097 ) || !refused( 67097, 4264514 ) ) ) ||
        ( quest.id == 65960 && available( 65961 ) ) ||
        ( quest.id == 65964 && available( 67116 ) ) )
      return false;
    if( quest.id == 65899 )
    {
      // Attunements alone must not open Good Intentions.
      for( auto id : { 66584, 66693, 66694 } )
        p.updateQuestsCompleted( id );
      duties.restore( p );
      for( auto content : { 20004, 20006, 20005 } )
      {
        if( available( quest.id ) || !duties.isUnlocked( content ) || !duties.complete( p, content ) )
          return false;
        auto restored = reload();
        if( maps.canAcceptQuest( *restored, quest.id, exd.getRow< Excel::Quest >( quest.id )->data() ) != ( content == 20005 ) )
          return false;
      }
    }
    if( !run( p, quest, false ) )
      return false;
  }
  auto ishgard = exd.getRow< Excel::Quest >( 67116 );
  auto restored = reload();
  if( !ishgard || !available( 67116 ) || !refused( 65964, 4261335 ) ||
      maps.questOfferState( *restored, 67116, 1010925, ishgard->data() ) != Event::EventHandler::QuestAvailability::Available ||
      maps.questOfferState( p, 67116, 1010925, ishgard->data() ) != Event::EventHandler::QuestAvailability::Available )
    return false;
  auto old = character( 0x10000a51 );
  for( const auto& quest : { Route{ 66720, 3, { { 1, 10004, Duty }, { 255, 4264514 } } },
                              Route{ 66721, 3, { { 1, 10009, Duty }, { 255, 4264514 } } } } )
  {
    auto& slot = old->getQuestByIndex( 0 );
    slot = Quest( static_cast< uint16_t >( quest.id ), 1, 0 );
    old->getDutyProgress().onQuest( *old, slot );
    if( !run( *old, quest, true ) )
      return false;
  }
  Logger::info( "Post-ARR passed 100 quests and 2 legacy saves, {} steps, {} scenes, {} kills, {} duty clears",
                steps, scenes, kills, cleared );
  return true;
}

bool Tests::testPostArr()
{
  // Rewards insert real inventory rows for the unassigned smoke character.
  // Require a clean fixture and release it even when a step fails.
  auto& db = Common::Service< Db::DbWorkerPool< Db::ZoneDbConnection > >::ref();
  auto rows = db.query( "SELECT (SELECT COUNT(*) FROM charaglobalitem WHERE CharacterId = 0) + "
                        "(SELECT COUNT(*) FROM charaiteminventory WHERE CharacterId = 0)" );
  if( !rows || !rows->next() || rows->getUInt( 1 ) )
  {
    Logger::error( "Post-ARR requires an empty smoke inventory" );
    return false;
  }
  rows.reset();
  const bool passed = runPostArr();
  db.waitForWrites();
  db.directExecute( "DELETE FROM charaiteminventory WHERE CharacterId = 0" );
  db.directExecute( "DELETE FROM charaglobalitem WHERE CharacterId = 0" );
  return passed;
}
