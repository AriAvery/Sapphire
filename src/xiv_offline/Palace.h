#pragma once

#include <cmath>
#include <cstdint>
#include <random>
#include <string>

namespace Sapphire::Entity { class Player; }

namespace Sapphire::World::Palace
{
  bool handleCommand( Entity::Player& player, const std::string& command );
  enum class HazardEvent : uint32_t { None, Mine, Weakness, Ambush, Pox, Interrupted, Potion, Victory, Casting, Impeding, Luring,
                                      Bombination, Aeroblast, Slowed, Dodged, Stormwind, Lumisphere, Whipcrack, Windburn };
  enum class TrapKind : uint32_t { Mine, Weakness, Impeding, Luring, Count };
#ifndef PALACE_TEST
  void showHazard( Entity::Player& player, uint32_t source, HazardEvent event );
  void advanceToEntrance( Entity::Player& player );
  void showBossAction( Entity::Player& player, uint32_t source, uint16_t action, bool casting,
                       float x, float y, float z, float facing );
#endif

  // Server-only director variables. Their lifetime is exactly one instance.
  enum : uint32_t { Route = 6000100, Guard = 6000101, Kills = 6000102 };
  constexpr uint32_t FirstGuardLayout = 6000101;
  constexpr uint32_t GuardCount = 3;
  constexpr uint32_t SitesPerRoom = 3;
  constexpr uint32_t TrapSiteCount = GuardCount * SitesPerRoom;
  constexpr uint32_t MimicLayout = 6000130;
  constexpr uint32_t FirstLureLayout = 6000160;
  constexpr uint32_t LureCount = 3;
  constexpr uint32_t FloorsPerSet = 10;
  constexpr uint32_t LastFloor = 200;
  enum : uint32_t { SetStart = 6000180, FloorNumber, SavedCheckpoint, RouteBag };
  constexpr uint32_t RouteCount = 4;
  constexpr float GoalRadius = 4.f;

  struct Room { float x, y, z; };
  // f1c1 walkable anchors, in the order checked by tools/check_palace_routes.py.
  constexpr Room Rooms[] = {
    { -355.f, 0.103f, 244.16f }, { -367.17f, 0.20f, 300.51f },
    { -300.05f, 0.208f, 245.17f }, { -419.27f, 0.20f, 300.23f },
    { -354.93f, 0.243f, 344.30f }, { -299.71f, 0.20f, 311.26f },
    { -288.43f, 0.345f, 183.26f }, { -234.75f, 0.4f, 242.08f }
  };
  constexpr uint8_t Routes[ RouteCount ][ GuardCount + 2 ] = {
    { 0, 1, 5, 2, 6 }, { 0, 1, 5, 2, 7 },
    { 0, 2, 5, 1, 3 }, { 0, 2, 5, 1, 4 }
  };

  // f1c1 planmap.lgb room locks, indexed like Rooms. The two wall IDs per
  // corridor come from bg.lgb. A zero means that end has no wall group.
  constexpr uint32_t RoomLocks[] = {
    6264256, 6264258, 6264266, 6264249, 6264260, 6264268, 6264264, 6264277
  };
  struct Corridor { uint8_t a, b; uint32_t wallAtA, wallAtB; };
  constexpr Corridor Corridors[] = {
    { 0, 1, 6279535, 6279536 }, { 0, 2, 6279564, 6279561 },
    { 1, 5, 6279537, 6279553 }, { 5, 2, 6279556, 6279551 },
    { 1, 3, 6279538, 0 }, { 1, 4, 6279531, 6279533 },
    { 2, 6, 6279552, 0 }, { 2, 7, 6279559, 6279558 }
  };

  inline bool checkpointFloor( uint32_t number )
  {
    return number && number % FloorsPerSet == 0;
  }

  constexpr bool deathgazeFloor( uint32_t number )
  {
    return number == 10;
  }

  constexpr uint32_t objectiveCount( uint32_t number )
  {
    return deathgazeFloor( number ) ? 1 : GuardCount;
  }

  constexpr uint32_t RouteMask = ( 1u << RouteCount ) - 1u;

  // Choose uniformly from the remaining route bag. Callers initialize the bag
  // to every route except the first one. A refill excludes the previous route
  // for its first draw only, then leaves it available later in the bag.
  template< class Rng >
  uint32_t nextRoute( uint32_t previous, uint32_t& remaining, Rng& rng )
  {
    uint32_t bag = remaining & RouteMask;
    if( !bag )
      bag = RouteMask;
    const uint32_t repeat = previous < RouteCount ? ( 1u << previous ) : 0;
    uint32_t choices = bag & ~repeat;
    if( !choices )
    {
      // A full bag always has another route. Refill if a stale bag contains
      // only the previous route so successive picks still differ.
      bag = RouteMask;
      choices = bag & ~repeat;
      if( !choices )
        choices = bag;
    }
    uint32_t count = 0;
    for( uint32_t bits = choices; bits; bits &= bits - 1 )
      ++count;
    std::uniform_int_distribution< uint32_t > dist( 0, count - 1 );
    uint32_t pick = dist( rng );
    uint32_t chosen = 0;
    for( uint32_t route = 0; route < RouteCount; ++route )
    {
      if( !( choices & ( 1u << route ) ) ) continue;
      if( pick-- == 0 )
      {
        chosen = route;
        break;
      }
    }
    remaining = bag & ~( 1u << chosen );
    return chosen;
  }

  inline const Room& target( uint32_t route, uint32_t kills )
  {
    return Rooms[ Routes[ route ][ kills + 1 ] ];
  }

  // Fallback for client-side doorway walls. Land six metres from the current
  // objective, outside both melee range and the four-metre completion radius.
  constexpr Room Landings[] = {
    Rooms[ 0 ], { -367.17f, 0.259f, 294.51f }, { -300.05f, 0.208f, 239.17f },
    { -419.27f, 0.250f, 294.23f }, { -354.93f, 0.295f, 338.30f },
    { -299.71f, 0.20f, 305.26f }, { -288.43f, 0.334f, 189.26f },
    { -234.75f, 0.351f, 236.08f }
  };

  // Halfway from the coffer pair to the room anchor. The landing itself is safe.
  // Site is zero-based 0..TrapSiteCount-1, three sites per guard room.
  inline Room trapPosition( uint32_t route, uint32_t site )
  {
    auto pos = Landings[ Routes[ route ][ site / SitesPerRoom + 1 ] ];
    pos.x += static_cast< float >( static_cast< int >( site % SitesPerRoom ) * 3 - 3 );
    pos.z += 3.f;
    return pos;
  }

  inline std::string directionTo( const Room& room, float x, float z, int nearby )
  {
    float dx = room.x - x, dz = room.z - z;
    const auto distance = std::lround( std::hypot( dx, dz ) );
    std::string direction;
    if( std::abs( dz ) > std::abs( dx ) * 0.4f )
      direction = dz > 0 ? "south" : "north";
    if( std::abs( dx ) > std::abs( dz ) * 0.4f )
      direction += dx > 0 ? "east" : "west";
    return distance <= nearby ? std::string( "nearby" ) : std::to_string( distance ) + "m " + direction;
  }

  inline std::string objective( uint32_t route, uint32_t kills, float x, float z, uint32_t number = 1 )
  {
    const auto count = objectiveCount( number );
    const auto where = directionTo( target( route, kills ), x, z, 4 );
    if( kills == count )
      return "The passage is open. Approach the exit " + where + " to clear Floor " + std::to_string( number ) + ".";
    if( deathgazeFloor( number ) )
      return "Floor " + std::to_string( number ) + ": Defeat the Palace Deathgaze (" + where + ").";
    return "Floor " + std::to_string( number ) + ": Defeat guard " + std::to_string( kills + 1 ) + " of " +
           std::to_string( count ) + " (" + where + ").";
  }
}
