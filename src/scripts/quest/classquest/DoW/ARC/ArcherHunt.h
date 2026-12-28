#pragma once

#include <Quest/Quest.h>
#include <array>

namespace Sapphire
{
  struct ArcherKill
  {
    uint8_t group;
    uint8_t count;
  };

  // Archer hunts store species in journal order, in AL, BH and optionally BL.
  template< size_t N >
  ArcherKill creditArcherKill( World::Quest& quest, uint32_t name, const std::array< uint32_t, N >& enemies,
                               uint8_t required )
  {
    static_assert( N == 2 || N == 3 );
    const uint8_t counts[] = { quest.getUI8AL(), quest.getUI8BH(), quest.getUI8BL() };
    for( uint8_t i = 0; i < N; ++i )
    {
      if( enemies[ i ] != name || counts[ i ] >= required )
        continue;

      const auto count = static_cast< uint8_t >( counts[ i ] + 1 );
      if( i == 0 )
        quest.setUI8AL( count );
      else if( i == 1 )
        quest.setUI8BH( count );
      else
        quest.setUI8BL( count );
      return { i, count };
    }
    return {};
  }
}
