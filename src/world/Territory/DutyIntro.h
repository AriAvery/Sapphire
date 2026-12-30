#pragma once

#include <cstdint>
#include <iterator>
#include <string_view>

namespace Sapphire::World
{
  struct DutyIntro
  {
    uint32_t movie{};
    uint32_t music{};
  };

  // 3.3 Cutscene IDs for the arena, distinct from the duty's opening.
  // Tam-Tara and Sastasha have their own orb and event-range triggers.
  constexpr DutyIntro dutyBossIntro( uint32_t contentId, std::string_view encounter, bool finalStep )
  {
    if( !finalStep )
    {
      // These routes split the last confrontation into two encounters.
      if( contentId == 15 && encounter == "MagitekArmor" )
        return { 276, 151 };
      if( contentId == 38 && encounter == "Ascians" )
        return { 900, 173 };
      return {};
    }

    constexpr uint16_t movies[] = {
      172,   0, 178,   0, 317, 170, 181, 184, 305, 302, // 1-10
      299, 311, 314, 308, 275, 121, 406, 420, 423, 500, // 11-20
      497, 494, 566, 578, 569, 651, 648, 654, 739, 743, // 21-30
      924, 696, 929, 921, 932, 913, 916, 901, 918, 1070, // 31-40
      1067, 1116, 1113, 1239, 1242                      // 41-45
    };
    if( !contentId || contentId > std::size( movies ) || !movies[ contentId - 1 ] )
      return {};

    // Use the captured ARR and Heavensward boss cues by default.
    const auto music = contentId == 15 ? 151u :
                       contentId == 16 || contentId == 38 ? 173u :
                       contentId >= 31 && contentId != 32 ? 309u : 38u;
    return { movies[ contentId - 1 ], music };
  }
}
