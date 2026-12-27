#pragma once

#include "Palace.h"

#include <cmath>

namespace Sapphire::World::Palace
{
  struct Cell { int x, z; };
  // Logical grid coordinates, indexed like Rooms.
  constexpr Cell Cells[] = {
    { 0, 0 }, { 0, 1 }, { 1, 0 }, { -1, 1 },
    { 0, 2 }, { 1, 1 }, { 1, -1 }, { 2, 0 }
  };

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

  inline uint32_t discover( uint32_t route, uint32_t seen, float x, float z, uint32_t number = 1 )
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
      if( nearExit || ( std::abs( x - cx ) <= 16.f && std::abs( z - cz ) <= 16.f ) )
        mask |= bit;
    }
    return mask;
  }

  struct Marker { float x, z; };

  // Only transient display data crosses the per-session channel.
  struct HudState
  {
    uint64_t stamp{};
    uint32_t instance{}, route{}, seen{}, kills{}, seconds{};
    uint32_t level{}, job{}, hp{}, maxHp{}, cleared{};
    uint32_t arm{}, armor{}, sight{}, strength{}, steel{};
    uint32_t strengthSeconds{}, steelSeconds{}, sightActive{}, nearby{};
    float x{}, z{}, facing{};
    uint32_t traps{}, weakSeconds{}, poxSeconds{}, castSeconds{}, purity{};
    HazardEvent alert{};
    uint32_t floorNumber{1}, inSet{}, impedeSeconds{}, lureSeconds{}, lures{};
  };

  inline bool visible( const HudState& s, uint64_t now )
  {
    return s.stamp && now >= s.stamp && now - s.stamp < 2000 &&
           s.route < RouteCount && s.kills <= objectiveCount( s.floorNumber ) && ( s.seen & 1 ) &&
           std::isfinite( s.x ) && std::isfinite( s.z ) && std::isfinite( s.facing );
  }

  // Position on the route's logical grid, clamped to the nearest path segment.
  inline Marker locate( uint32_t route, float x, float z, uint32_t number = 1 )
  {
    if( route >= RouteCount || !std::isfinite( x ) || !std::isfinite( z ) )
      return { 0.f, 0.f };

    const uint32_t exitIndex = objectiveCount( number ) + 1;
    Marker best{ 0.f, 0.f };
    float bestDistance = -1.f;
    for( uint32_t i = 0; i < exitIndex; ++i )
    {
      const uint32_t a = Routes[ route ][ i ];
      const uint32_t b = Routes[ route ][ i + 1 ];
      float ax, az, bx, bz;
      roomCenter( a, ax, az );
      roomCenter( b, bx, bz );

      const float dx = bx - ax;
      const float dz = bz - az;
      const float length2 = dx * dx + dz * dz;
      float t = length2 > 0.f ? ( ( x - ax ) * dx + ( z - az ) * dz ) / length2 : 0.f;
      t = t < 0.f ? 0.f : ( t > 1.f ? 1.f : t );

      const float px = ax + t * dx;
      const float pz = az + t * dz;
      const float ex = x - px;
      const float ez = z - pz;
      const float distance = ex * ex + ez * ez;
      if( bestDistance < 0.f || distance < bestDistance )
      {
        bestDistance = distance;
        best.x = static_cast<float>( Cells[ a ].x ) +
                 t * static_cast<float>( Cells[ b ].x - Cells[ a ].x );
        best.z = static_cast<float>( Cells[ a ].z ) +
                 t * static_cast<float>( Cells[ b ].z - Cells[ a ].z );
      }
    }
    return best;
  }
}
