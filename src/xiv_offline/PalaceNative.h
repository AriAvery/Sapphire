#pragma once

#include "PalaceItems.h"
#include "PalaceHud.h"

#include <array>

namespace Sapphire::World::Palace
{
  // DeepDungeonMap5X layout 0, row-major indices of the f1c1 room locks.
  constexpr uint8_t MapCell[] = { 6, 11, 7, 10, 16, 12, 2, 8 };
  static_assert( std::size( MapCell ) == std::size( Rooms ) );
  static_assert( LastFloor <= 255 && RouteCount <= 256 && std::size( Rooms ) <= 8 && GuardCount <= 255 );
  static_assert( MaxRank <= 255 && MaxPomanders <= 3 );

  // The client looks up the duty title by director content ID. The
  // simulation and the script stay bound to the f1c1 instance (60001).
  constexpr uint16_t setContentId( uint32_t floor )
  {
    if( !floor || floor > LastFloor ) return 0;
    // Only the first five sets have duty rows in 3.3. Keep the original
    // director for later sets so map and inventory orders still work.
    return floor <= 50 ? static_cast< uint16_t >( 60001 + ( floor - 1 ) / FloorsPerSet ) : 60001;
  }

  // The client adds the offset of its selected duty to the floor byte.
  constexpr uint8_t nativeFloor( uint32_t number )
  {
    const auto duty = setContentId( number );
    return duty ? static_cast< uint8_t >( number - ( duty - 60001u ) * FloorsPerSet ) : 0;
  }

  inline std::array< uint8_t, 25 > nativeRooms( uint32_t route, uint32_t seen, uint32_t number )
  {
    std::array< uint8_t, 25 > cells{};
    if( route >= RouteCount || !number || number > LastFloor )
      return cells;

    constexpr uint8_t North = 1, South = 2, West = 4, East = 8;
    constexpr uint8_t Exit = 0x20, Entry = 0x40, Seen = 0x80;

    const auto count = objectiveCount( number ) + 2;
    uint32_t previous = 0;
    for( uint32_t i = 0; i < count; ++i )
    {
      const uint32_t room = Routes[ route ][ i ];
      const uint32_t index = MapCell[ room ];
      uint8_t bits = 0;
      if( i == 0 ) bits |= Entry;
      if( i + 1 == count ) bits |= Exit;
      if( seen & ( 1u << room ) ) bits |= Seen;
      if( i )
      {
        const auto delta = static_cast< int32_t >( index ) - static_cast< int32_t >( previous );
        if( delta == 5 ) { cells[ previous ] |= South; bits |= North; }
        else if( delta == -5 ) { cells[ previous ] |= North; bits |= South; }
        else if( delta == 1 ) { cells[ previous ] |= East; bits |= West; }
        else if( delta == -1 ) { cells[ previous ] |= West; bits |= East; }
      }
      cells[ index ] |= bits;
      previous = index;
    }
    return cells;
  }

  // The key has ten intermediate states and lights at 11.
  constexpr uint8_t passageProgress( uint32_t number, uint32_t kills )
  {
    const auto required = objectiveCount( number );
    return kills >= required ? 11 : static_cast< uint8_t >( kills * 11 / required );
  }

  inline const char* pomanderCommand( uint32_t slot )
  {
    switch( slot )
    {
      case 1: return "sight";
      case 2: return "strength";
      case 3: return "steel";
      case 7: return "purity";
      default: return nullptr;
    }
  }

  template< typename Floor >
  uint32_t packedPomanders( Floor& floor )
  {
    const auto pack = [ &floor ]( uint32_t slot, uint32_t key ) -> uint32_t
    {
      const auto count = floor.getCustomVar( key );
      return ( count > MaxPomanders ? MaxPomanders : count ) << ( slot * 2 );
    };
    return pack( 1, Sight ) | pack( 2, Strength ) | pack( 3, Steel ) | pack( 7, Purity );
  }
}
