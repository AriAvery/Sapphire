#pragma once

#include "CommonGen.h"

#include <cstdint>
#include <vector>

namespace Sapphire::World::CompanionCombat
{
  // Ordered by value when sync leaves only one or two active slots.
  // Lower-level alternatives fill gaps until the preferred skill unlocks.
  inline std::vector< uint16_t > crossClassPriority( Common::ClassJob job )
  {
    using Common::ClassJob;

    switch( job )
    {
      case ClassJob::Gladiator:
        return { 32, 34, 36, 123, 129, 57, 59, 80, 101, 65 };
      case ClassJob::Paladin:
        return { 32, 34, 36, 123, 129 };

      case ClassJob::Marauder:
        return { 18, 12, 59, 57, 13, 80, 101, 65, 123, 129 };
      case ClassJob::Warrior:
        return { 18, 12, 59, 57, 13 };

      case ClassJob::Darkknight:
        return { 18, 12, 32, 34, 36 };

      case ClassJob::Pugilist:
        return { 80, 85, 34, 36, 32, 101, 104, 77, 12, 13 };
      case ClassJob::Monk:
        return { 80, 85, 34, 36, 32 };

      case ClassJob::Lancer:
        return { 59, 34, 57, 36, 65, 32, 101, 104, 12, 13 };
      case ClassJob::Dragoon:
        return { 59, 34, 57, 36, 65, 32 };

      case ClassJob::Archer:
        return { 59, 80, 85, 57, 65, 77, 34, 32, 12, 13 };
      case ClassJob::Rogue:
        return { 59, 80, 85, 57, 65, 101, 99, 104, 34, 32 };
      case ClassJob::Bard:
      case ClassJob::Ninja:
        return { 59, 80, 85, 57, 65, 77 };

      case ClassJob::Machinist:
        return { 101, 80, 99, 85, 104, 77 };

      case ClassJob::Conjurer:
        return { 150, 169, 175, 143, 146, 101, 104, 59, 65, 12 };
      case ClassJob::Whitemage:
        return { 150, 169, 175, 143, 146 };

      case ClassJob::Scholar:
      case ClassJob::Astrologian:
        return { 150, 123, 121, 129, 143 };

      case ClassJob::Thaumaturge:
        return { 101, 104, 169, 175, 190, 59, 65, 123, 129, 12 };
      case ClassJob::Blackmage:
        return { 101, 104, 169, 175, 190 };

      case ClassJob::Arcanist:
        return { 150, 101, 104, 143, 146, 59, 65, 123, 129, 12 };
      case ClassJob::Summoner:
        return { 150, 101, 104, 143, 146 };

      default:
        return {};
    }
  }
}
