#pragma once

#include "Palace.h"

#include <algorithm>
#include <iterator>
#include <random>

namespace Sapphire::World::Palace
{
  // All of this state belongs to one attempt. No gear or inventory records change.
  enum : uint32_t
  {
    SeenRooms = 6000103, Arm, Armor, Sight, Strength, Steel, StrengthUntil, SteelUntil, SightActive, Opened,
    RewardBase
  };
  constexpr uint32_t MaxRank = 99;
  constexpr uint32_t SyncRank = 3;
  constexpr uint32_t MaxPomanders = 3;
  constexpr uint64_t EffectMs = 8 * 60 * 1000;
  constexpr uint32_t NormalCount = 6;
  constexpr uint32_t CofferCount = 8;
  inline uint32_t cofferModel( uint32_t index )
  {
    return index >= NormalCount ? 2006625 : index % 2 ? 2006624 : 2003800;
  }
  enum : uint32_t
  {
    MimicIndex = 6000140, BronzePending, Mimic, Triggered, WeakUntil,
    CastStart, CastEnd, CastHp, PoxUntil, PoxTick, Purity, AlertUntil, Alert,
    TrapSite0, TrapSite1, TrapKind0, TrapKind1, LureAt, Lure0, Lure1, Lure2
  };
  constexpr uint32_t FirstCofferLayout = 6000300;
  static_assert( TrapSiteCount <= 32 && LureCount <= SitesPerRoom );
  // The same room can be visited in a different order on the next floor.
  constexpr uint32_t trapLayout( uint32_t route, uint32_t site )
  {
    if( route >= RouteCount || site >= TrapSiteCount ) return 0;
    const uint32_t room = Routes[ route ][ site / SitesPerRoom + 1 ];
    return 6000400 + room * SitesPerRoom + site % SitesPerRoom;
  }
  constexpr uint32_t CofferClosed = 1u << 1, CofferGone = 1u << 3;
  inline std::string cofferName( uint32_t index )
  {
    return "PalaceCoffer_" + std::to_string( index );
  }

  template< typename Floor >
  void resetFloor( Floor& floor )
  {
    const uint32_t keys[] = {
      Kills, SeenRooms, SightActive, Opened, MimicIndex, BronzePending, Mimic, Triggered,
      WeakUntil, CastStart, CastEnd, CastHp, AlertUntil, Alert,
      TrapSite0, TrapSite1, TrapKind0, TrapKind1, LureAt, Lure0, Lure1, Lure2
    };
    for( auto key : keys )
      if( floor.getCustomVar( key ) )
        floor.setCustomVar( key, 0 );
    for( uint32_t i = 0; i < NormalCount; ++i )
      if( floor.getCustomVar( RewardBase + i ) )
        floor.setCustomVar( RewardBase + i, 0 );
  }

  template< typename Floor >
  void resetItems( Floor& floor )
  {
    resetFloor( floor );
    const uint32_t keys[] = {
      Guard, Arm, Armor, Sight, Strength, Steel, StrengthUntil, SteelUntil,
      Purity, PoxUntil, PoxTick, FloorNumber
    };
    for( auto key : keys )
      if( floor.getCustomVar( key ) )
        floor.setCustomVar( key, 0 );
  }

  // Roll every coffer independently from the caller's RNG so repeats are possible.
  template< typename Floor, typename Rng >
  void rollRewards( Floor& floor, Rng& rng )
  {
    constexpr uint32_t GoldKinds[] = { Sight, Strength, Steel };
    constexpr uint32_t SilverKinds[] = { Arm, Armor };
    std::uniform_int_distribution< uint32_t > goldDist( 0, std::size( GoldKinds ) - 1 );
    std::uniform_int_distribution< uint32_t > silverDist( 0, std::size( SilverKinds ) - 1 );
    for( uint32_t i = 0; i < NormalCount; ++i )
    {
      const auto key = i % 2 ? SilverKinds[ silverDist( rng ) ] : GoldKinds[ goldDist( rng ) ];
      floor.setCustomVar( RewardBase + i, key );
    }
    // One bronze chest is a mimic; the other is an instant heal.
    std::uniform_int_distribution< uint32_t > mimicDist( NormalCount, CofferCount - 1 );
    floor.setCustomVar( MimicIndex, mimicDist( rng ) );
  }

  // Pick two distinct trap kinds and two distinct guard rooms, then an
  // independent site offset in each room.
  template< typename Floor, typename Rng >
  void rollTraps( Floor& floor, Rng& rng )
  {
    std::uniform_int_distribution< uint32_t > kindDist( 0, static_cast< uint32_t >( TrapKind::Count ) - 1 );
    const auto kind0 = kindDist( rng );
    auto kind1 = kindDist( rng );
    while( kind1 == kind0 )
      kind1 = kindDist( rng );
    std::uniform_int_distribution< uint32_t > roomDist( 0, GuardCount - 1 );
    const auto room0 = roomDist( rng );
    auto room1 = roomDist( rng );
    while( room1 == room0 )
      room1 = roomDist( rng );
    std::uniform_int_distribution< uint32_t > siteDist( 0, SitesPerRoom - 1 );
    const uint32_t site0 = room0 * SitesPerRoom + siteDist( rng );
    const uint32_t site1 = room1 * SitesPerRoom + siteDist( rng );
    floor.setCustomVar( TrapKind0, kind0 );
    floor.setCustomVar( TrapKind1, kind1 );
    if( checkpointFloor( floor.getCustomVar( FloorNumber ) ) )
    {
      floor.setCustomVar( TrapSite0, TrapSiteCount );
      floor.setCustomVar( TrapSite1, TrapSiteCount );
      floor.setCustomVar( Triggered, 3 );
      return;
    }
    floor.setCustomVar( TrapSite0, site0 );
    floor.setCustomVar( TrapSite1, site1 );
    floor.setCustomVar( Triggered, 0 );
  }

  // Bitmask of untriggered trap sites, revealed only while Sight is active.
  template< typename Floor >
  uint32_t visibleTraps( Floor& floor )
  {
    if( !floor.getCustomVar( SightActive ) )
      return 0;
    const auto triggered = floor.getCustomVar( Triggered );
    uint32_t mask = 0;
    for( uint32_t slot = 0; slot < 2; ++slot )
    {
      if( triggered & ( 1u << slot ) ) continue;
      const auto site = floor.getCustomVar( slot ? TrapSite1 : TrapSite0 );
      if( site < TrapSiteCount ) mask |= 1u << site;
    }
    return mask;
  }

  template< typename Floor >
  bool isPalaceEnemy( Floor& floor, uint32_t id )
  {
    if( !id )
      return false;
    const auto guard = floor.getCustomVar( Guard );
    if( guard && guard == id )
      return true;
    const auto mimic = floor.getCustomVar( Mimic );
    if( mimic && mimic == id )
      return true;
    for( uint32_t i = 0; i < LureCount; ++i )
    {
      const auto lure = floor.getCustomVar( Lure0 + i );
      if( lure && lure == id )
        return true;
    }
    return false;
  }

  // Put the first pair in front of the entry, and the others beside the
  // tested landing pads in guard rooms one and two.
  inline Room cofferPosition( uint32_t route, uint32_t index )
  {
    if( index >= NormalCount )
    {
      auto pos = Landings[ Routes[ route ][ index - NormalCount + 1 ] ];
      pos.x += 4.f;
      return pos;
    }
    auto pos = Landings[ Routes[ route ][ index / 2 ] ];
    pos.x += index % 2 ? 1.5f : -1.5f;
    if( index < 2 )
      pos.z += 3.f;
    return pos;
  }

  struct Nearby
  {
    uint32_t count = 0, nearest = CofferCount;
  };

  template< typename Floor, typename Position >
  Nearby nearbyCoffers( Floor& floor, const Position& player, uint32_t selected = CofferCount )
  {
    Nearby result;
    const auto route = floor.getCustomVar( Route );
    if( route >= RouteCount || deathgazeFloor( floor.getCustomVar( FloorNumber ) ) )
      return result;
    const auto opened = floor.getCustomVar( Opened );
    float best = 50.f;
    for( uint32_t i = 0; i < CofferCount; ++i )
    {
      if( ( selected != CofferCount && i != selected ) || ( opened & ( 1u << i ) ) ) continue;
      const auto pos = cofferPosition( route, i );
      const float dx = pos.x - player.x, dy = pos.y - player.y, dz = pos.z - player.z;
      const float distance = dx * dx + dy * dy + dz * dz;
      if( distance <= 7.f * 7.f )
      {
        ++result.count;
        if( distance < best )
        {
          best = distance;
          result.nearest = i;
        }
      }
    }
    return result;
  }

  inline const char* itemName( uint32_t key )
  {
    switch( key )
    {
      case Arm: return "Aetherpool Arm";
      case Armor: return "Aetherpool Armor";
      case Sight: return "Sight";
      case Strength: return "Strength";
      case Steel: return "Steel";
      default: return "";
    }
  }

  template< typename Floor >
  std::string collect( Floor& floor, uint32_t index )
  {
    if( index >= CofferCount || ( floor.getCustomVar( Opened ) & ( 1u << index ) ) )
      return {};
    if( index >= NormalCount )
    {
      if( floor.getCustomVar( BronzePending ) )
        return {};
      floor.setCustomVar( Opened, floor.getCustomVar( Opened ) | ( 1u << index ) );
      floor.setCustomVar( BronzePending, index );
      return "Bronze coffer - You open the chest.";
    }
    const auto key = floor.getCustomVar( RewardBase + index );
    if( ( index % 2 == 0 && key != Sight && key != Strength && key != Steel ) ||
        ( index % 2 == 1 && key != Arm && key != Armor ) )
      return {};
    if( key == Arm || key == Armor )
    {
      auto target = key;
      if( floor.getCustomVar( target ) >= MaxRank )
      {
        const auto other = target == Arm ? Armor : Arm;
        if( floor.getCustomVar( other ) < MaxRank )
          target = other;
        else
        {
          floor.setCustomVar( Opened, floor.getCustomVar( Opened ) | ( 1u << index ) );
          return std::string( "Silver coffer - " ) + itemName( Arm ) + " and " + itemName( Armor ) +
                 " are already at maximum rank. Progress is saved on clear.";
        }
      }
      const auto count = floor.getCustomVar( target ) + 1;
      floor.setCustomVar( Opened, floor.getCustomVar( Opened ) | ( 1u << index ) );
      floor.setCustomVar( target, count );
      return std::string( "Silver coffer - " ) + itemName( target ) + " +" + std::to_string( count ) +
             ". Progress is saved on clear.";
    }
    const auto count = floor.getCustomVar( key ) + 1;
    if( count > MaxPomanders )
      return {};
    floor.setCustomVar( Opened, floor.getCustomVar( Opened ) | ( 1u << index ) );
    floor.setCustomVar( key, count );
    return std::string( "Gold coffer - You obtain a pomander of " ) + itemName( key ) + ".";
  }

  template< typename Floor, typename Position >
  std::string openCoffer( Floor& floor, const Position& player, uint32_t selected = CofferCount )
  {
    const auto index = nearbyCoffers( floor, player, selected ).nearest;
    if( index == CofferCount )
      return "No unopened coffers within 7 metres.";
    auto chest = floor.getEObjByName( cofferName( index ) );
    if( !chest || chest->getPermissionInvisibility() )
      return "This coffer is unavailable.";
    auto message = collect( floor, index );
    if( message.empty() )
      return "You cannot carry any more.";
    // Permission hides the target. The third timeline removes the mesh.
    chest->setAnimation( CofferGone );
    chest->setHidden( true );
    return message;
  }

  inline uint32_t secondsLeft( uint64_t until, uint64_t now )
  {
    return until > now ? static_cast< uint32_t >( ( until - now + 999 ) / 1000 ) : 0;
  }

  template< typename Floor >
  std::string usePomander( Floor& floor, const std::string& name, uint64_t now )
  {
    if( name == "purity" )
    {
      if( floor.getCustomVar( PoxUntil ) <= now )
        return "You are not afflicted with Accursed Pox.";
      const auto count = floor.getCustomVar( Purity );
      if( !count )
        return "No pomanders of Purity left.";
      floor.setCustomVar( Purity, count - 1 );
      floor.setCustomVar( PoxUntil, 0 );
      floor.setCustomVar( PoxTick, 0 );
      floor.setCustomVar( AlertUntil, 0 );
      return "Purity removes Accursed Pox.";
    }
    const uint32_t key = name == "sight" ? Sight : name == "strength" ? Strength : name == "steel" ? Steel : 0;
    const auto route = floor.getCustomVar( Route );
    if( !key || route >= RouteCount )
      return "Use !palace use sight, strength, steel or purity.";
    if( key == Sight && deathgazeFloor( floor.getCustomVar( FloorNumber ) ) )
      return "The arena has no hidden traps. You keep your pomander of Sight.";
    const auto effect = key == Sight ? SightActive : key == Strength ? StrengthUntil : SteelUntil;
    if( floor.getCustomVar( effect ) > ( key == Sight ? 0 : now ) )
      return std::string( itemName( key ) ) + " is already active.";
    const auto count = floor.getCustomVar( key );
    if( !count )
      return std::string( "No pomanders of " ) + itemName( key ) + " left.";
    floor.setCustomVar( key, count - 1 );
    if( key == Sight )
    {
      uint32_t rooms = 0;
      for( auto room : Routes[ route ] )
        rooms |= 1u << room;
      floor.setCustomVar( SeenRooms, rooms );
      floor.setCustomVar( SightActive, 1 );
      return "Sight reveals the map and marks armed traps on the ground.";
    }
    floor.setCustomVar( effect, now + EffectMs );
    return key == Strength ? "Strength increases damage and healing by 30% for 8 minutes."
                           : "Steel reduces damage taken by 40% for 8 minutes.";
  }

  // Each rank adds 10% attack or mitigation. Apply pomanders multiplicatively
  // and round only once so small level-one hits benefit from both effects.
  inline uint32_t scaled( uint32_t amount, uint64_t percent, uint64_t buff, uint64_t penalty = 100 )
  {
    if( !amount ) return 0;
    const auto value = ( amount * percent * buff * penalty + 500000 ) / 1000000;
    return value > UINT32_MAX ? UINT32_MAX : value ? static_cast< uint32_t >( value ) : 1;
  }

  template< typename Floor >
  uint32_t outgoing( Floor& floor, uint32_t amount, uint64_t now )
  {
    const auto rank = std::min< uint64_t >( floor.getCustomVar( Arm ), SyncRank );
    const uint64_t buff = floor.getCustomVar( StrengthUntil ) > now ? 130 : 100;
    const bool pox = floor.getCustomVar( PoxUntil ) > now;
    const uint64_t weak = floor.getCustomVar( WeakUntil ) > now ? ( pox ? 72 : 80 ) : ( pox ? 90 : 100 );
    return scaled( amount, 100 + 10 * rank, buff, weak );
  }

  template< typename Floor >
  uint32_t incoming( Floor& floor, uint32_t amount, uint64_t now )
  {
    const auto rank = std::min< uint64_t >( floor.getCustomVar( Armor ), SyncRank );
    const uint64_t buff = floor.getCustomVar( SteelUntil ) > now ? 60 : 100;
    const uint64_t weak = floor.getCustomVar( WeakUntil ) > now ? 120 : 100;
    return scaled( amount, 100 - 10 * rank, buff, weak );
  }

  template< typename Floor >
  uint32_t healing( Floor& floor, uint32_t amount, uint64_t now )
  {
    return scaled( amount, 100, floor.getCustomVar( StrengthUntil ) > now ? 130 : 100 );
  }
}
