#pragma once

#include "Palace.h"

#include <cmath>

namespace Sapphire::World::Palace
{
  // Physical room centers in world x,z. Large rooms are centered away from
  // their walkable anchors in Rooms.
  inline void roomCenter( uint32_t room, float& x, float& z )
  {
    x = Rooms[ room ].x;
    z = Rooms[ room ].z;
    if( room == 4 )
    {
      x = -355.f;
      z = 358.f;
    }
    else if( room == 5 )
    {
      x = -300.f;
      z = 300.f;
    }
    else if( room == 7 )
    {
      x = -235.f;
      z = 256.f;
    }
  }

  // Keep the last occupied room while crossing a corridor. Sight reveals
  // rooms without moving the player's marker.
  constexpr uint32_t CurrentRoom = 6000189;
  inline uint32_t discover( uint32_t route, uint32_t seen, float x, float z,
                            uint32_t number = 1, uint32_t* occupied = nullptr )
  {
    if( route >= RouteCount )
      return 0;

    const uint32_t exitIndex = objectiveCount( number ) + 1;
    uint32_t mask = 1u; // Room 0 is always known on a valid route.
    for( uint32_t i = 0; i <= exitIndex; ++i )
    {
      const uint32_t room = Routes[ route ][ i ];
      const uint32_t bit = 1u << room;
      if( seen & bit )
        mask |= bit;

      float cx, cz;
      roomCenter( room, cx, cz );
      // Some exits stand on the near side of a large room. Reveal the
      // passage on approach, before entering the four-metre clear radius.
      const auto& anchor = Rooms[ room ];
      const bool nearExit = i == exitIndex && std::hypot( x - anchor.x, z - anchor.z ) <= 10.f;
      const bool inside = std::abs( x - cx ) <= 16.f && std::abs( z - cz ) <= 16.f;
      if( nearExit || inside )
      {
        mask |= bit;
        if( occupied && inside ) *occupied = room;
      }
    }
    return mask;
  }
}
