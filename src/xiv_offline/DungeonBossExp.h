#pragma once

#include <cstdint>

namespace Sapphire::World
{
  // Base kill XP for the 3.3 routes, before player bonuses and the
  // offline rate. See docs/capture-audit/project-followup.md#dungeon-boss-xp.
  // Match exact layouts. Shared names, lockouts and required actors also
  // identify helpers, boss parts, ordinary packs and environmental objectives.
  struct BossKill
  {
    uint32_t layout;
    uint32_t exp;
  };

  struct DungeonBossRewards
  {
    uint32_t territory;
    BossKill kills[ 6 ];
  };

  inline constexpr DungeonBossRewards dungeonBossRewards[] = {
    { 169, { { 3642541, 1918 }, { 3642543, 3197 }, { 3446839, 5755 } } }, // Toto-Rak
    { 164, { { 1332316, 2319 } } }, // Tam-Tara
    { 161, { { 2790179, 1429 }, { 4086970, 2381 }, { 2790304, 4287 } } }, // Copperbell
    { 157, { { 4035011, 1111 }, { 3988325, 1111 }, { 4035056, 1111 }, { 3978771, 3333 } } }, // Sastasha
    { 166, { { 3633770, 2241 }, { 3633631, 1867 }, { 3633633, 1867 }, { 3632938, 6722 } } }, // Haukke
    { 158, { { 3992765, 2786 }, { 4102301, 3715 }, { 3997806, 4644 }, { 3977791, 8359 } } }, // Brayflox
    { 163, { { 4002742, 5358 }, { 4002814, 8037 }, { 4003478, 13395 } } }, // Qarn
    { 170, { { 4272307, 6124 }, { 4090078, 9185 }, { 4090098, 15309 } } }, // Cutter's Cry
    { 168, { { 4000969, 6651 }, { 4240164, 9976 }, { 4001014, 16627 } } }, // Stone Vigil
    { 171, { { 70001301, 7042 }, { 70001302, 10563 }, { 70001303, 17605 } } }, // Dzemael Darkhold
    { 172, { { 4021158, 7918 }, { 3757607, 11877 }, { 3748961, 19795 } } }, // Aurum Vale
    { 159, { { 4084017, 9431 }, { 4084019, 14147 }, { 4084028, 23578 } } }, // Wanderer's Palace
    { 167, { { 3995259, 9431 }, { 3995506, 14147 }, { 3995394, 23578 } } }, // Amdapor Keep
    { 217, { { 4248840, 9431 }, { 4249473, 12575 }, { 4249676, 15719 }, { 4302710, 23578 } } }, // Castrum Meridianum
    { 224, { { 4304853, 9431 }, { 4305469, 12575 }, { 4305650, 15719 }, { 4305689, 15719 }, { 4323731, 23578 }, { 4331588, 31437 } } }, // Praetorium
    { 160, { { 4378133, 9431 }, { 4378134, 12575 }, { 4390603, 15719 }, { 4378135, 23578 } } }, // Pharos Sirius
    { 349, { { 4497410, 9431 }, { 4498668, 14147 }, { 4507086, 23578 } } }, // Copperbell (Hard)
    { 350, { { 4498540, 9431 }, { 4505862, 14147 }, { 4509150, 23578 } } }, // Haukke (Hard)
    { 362, { { 4598120, 9431 }, { 4598126, 14147 }, { 4599073, 23578 } } }, // Brayflox (Hard)
    { 360, { { 4600222, 9431 }, { 4600223, 14147 }, { 4600224, 23578 } } }, // Halatali (Hard)
    { 363, { { 4577658, 9431 }, { 4578116, 14147 }, { 4579347, 23578 } } }, // Lost City of Amdapor
    { 361, { { 4685196, 9431 }, { 4685199, 14147 }, { 4724958, 23578 } } }, // Hullbreaker Isle
    { 373, { { 4746722, 9431 }, { 4752990, 14147 }, { 4753365, 23578 } } }, // Tam-Tara (Hard)
    { 365, { { 9250001, 9431 }, { 9250002, 14147 }, { 9250003, 23578 } } }, // Stone Vigil (Hard)
    { 367, { { 4893332, 9431 }, { 4893336, 14147 }, { 4893337, 23578 } } }, // Qarn (Hard)
    { 371, { { 70002712, 9431 }, { 70002727, 14147 }, { 70002743, 23578 } } }, // Snowcloak
    { 387, { { 4887906, 9431 }, { 4888017, 14147 }, { 4888166, 23578 } } }, // Sastasha (Hard)
    { 150, { { 70003214, 9431 }, { 70003227, 14147 }, { 70003237, 23578 } } }, // Keeper of the Lake
    { 441, { { 70003716, 30113 }, { 70003733, 46640 }, { 70003742, 83158 }, { 5777779, 30113 }, { 5777981, 46640 }, { 5778002, 83158 } } }, // Sohm Al
    { 435, { { 70003916, 40151 }, { 70003933, 62187 }, { 70003948, 105867 } } }, // The Aery
    { 421, { { 70003416, 48206 }, { 70003429, 74250 }, { 70003451, 128851 } } }, // The Vault
  };

  constexpr uint32_t dungeonBossBaseExp( uint32_t territory, uint32_t layout )
  {
    for( const auto& dungeon : dungeonBossRewards )
    {
      if( dungeon.territory != territory )
        continue;
      for( const auto& kill : dungeon.kills )
        if( kill.layout == layout )
          return kill.exp;
      break;
    }
    return 0;
  }
}
