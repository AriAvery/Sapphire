#ifndef PALACE_TEST
#include <ScriptObject.h>
#include <Territory/InstanceContent.h>
#include <Util/Util.h>
#include <Actor/EventObject.h>
#include <Actor/Player.h>
#include <Actor/BNpc.h>
#include <StatusEffect/StatusEffect.h>
#include <Network/Util/PacketUtil.h>
#include "../../../xiv_offline/OfflineMode.h"
#include "../../../xiv_offline/Palace.h"
#include "../../../xiv_offline/PalaceHud.h"
#endif
#include "../../../xiv_offline/PalaceProgress.h"

#include <random>

using namespace Sapphire;

class ThePalaceoftheDeadFloors110 : public Sapphire::ScriptAPI::InstanceContentScript
{
  static constexpr auto Passage = "PalaceFloorOne_Passage";
  static constexpr uint32_t SaveOwner = World::Palace::RewardBase + World::Palace::CofferCount;

  static std::mt19937& randomEngine()
  {
    static thread_local std::mt19937 rng{ std::random_device{}() };
    return rng;
  }

  static void discoverRooms( InstanceContent& instance, Entity::Player& player, uint32_t route )
  {
    namespace P = World::Palace;
    const auto pos = player.getPos();
    const auto seen = instance.getCustomVar( P::SeenRooms );
    auto current = static_cast< uint32_t >( instance.getCustomVar( P::CurrentRoom ) );
    const auto rooms = P::discover( route, seen, pos.x, pos.z, instance.getCustomVar( P::FloorNumber ), &current );
    if( current != instance.getCustomVar( P::CurrentRoom ) )
      instance.setCustomVar( P::CurrentRoom, current );
    if( rooms != seen )
      instance.setCustomVar( P::SeenRooms, rooms );
  }

  // Bind each native lock or wall at most once. Reset the old path before
  // the entrance warp so both current viewers and late spawns see the change.
  static void openRoute( InstanceContent& instance, uint32_t route, uint32_t number )
  {
    namespace P = World::Palace;
    const auto& rooms = P::Routes[ route ];
    const auto length = P::objectiveCount( number ) + 2;
    uint32_t layout = 6000200;
    auto bind = [&]( uint8_t room, uint32_t base, uint32_t group, bool open ) {
      if( !group ) return;
      const auto name = "PalaceGroup_" + std::to_string( group );
      const auto id = layout++;
      auto object = instance.getEObjByName( name );
      if( !object )
      {
        if( !open ) return;
        const auto& pos = P::Rooms[ room ];
        object = instance.addEObj( name, base, group, id, 2, { pos.x, pos.y, pos.z }, 1.f, 0.f, 0 );
      }
      // First timeline closes, second releases the native collision.
      object->setAnimation( open ? 1u << 2 : 1u << 1 );
    };
    for( uint8_t room = 0; room < std::size( P::Rooms ); ++room )
      bind( room, 2000182, P::RoomLocks[ room ], std::find( rooms, rooms + length, room ) != rooms + length );
    for( const auto& edge : P::Corridors )
    {
      bool open = false;
      for( uint32_t i = 1; i < length; ++i )
        if( ( edge.a == rooms[ i - 1 ] && edge.b == rooms[ i ] ) ||
            ( edge.b == rooms[ i - 1 ] && edge.a == rooms[ i ] ) )
          open = true;
      bind( edge.a, 2002872, edge.wallAtA, open );
      bind( edge.b, 2002872, edge.wallAtB, open );
    }
  }

  static void announce( InstanceContent& instance, const std::string& message )
  {
    for( const auto& [ id, player ] : instance.getPlayers() )
      if( player && player->isConnected() && instance.isPlayerBound( id ) )
        Network::Util::Packet::sendChat( *player, Common::ChatType::SystemMessage, message );
  }

  static auto spawnEnemy( InstanceContent& instance, const World::Palace::Room& room,
                          uint32_t layout, uint32_t hp, bool boss = false )
  {
    const bool mimic = layout == World::Palace::MimicLayout;
    auto info = std::make_shared< Common::BNpcCacheEntry >();
    info->BaseId = boss ? 58 : mimic ? 2717 : 1346;
    info->NameId = boss ? 4986 : mimic ? 2566 : 143;
    info->Level = 1;
    info->instanceId = layout;
    const bool lure = layout >= World::Palace::FirstLureLayout &&
                      layout < World::Palace::FirstLureLayout + World::Palace::LureCount;
    info->ActiveType = lure ? 0 : 1;
    info->WanderingRange = boss || mimic || lure ? 0 : 1;
    info->x = room.x;
    info->y = room.y;
    info->z = room.z;
    auto enemy = std::make_shared< Entity::BNpc >( instance.getNextActorId(), info, instance,
                                                   hp, Common::BNpcType::Enemy );
    enemy->init();
    enemy->setEncounterHp( hp );
    enemy->resetFlags( 0 );
#ifndef PALACE_TEST
    if( boss ) enemy->setFlag( Entity::Immobile | Entity::NoRoam );
#endif
    enemy->setPos( { room.x, room.y, room.z }, false );
    instance.pushActor( enemy );
    return enemy;
  }

  static void spawnGuard( InstanceContent& instance )
  {
    namespace P = World::Palace;
    const auto kills = instance.getCustomVar( P::Kills );
    const auto& room = P::target( instance.getCustomVar( P::Route ), kills );
    const bool finalGuard = kills + 1 == P::GuardCount && P::checkpointFloor( instance.getCustomVar( P::FloorNumber ) );
    const bool boss = P::deathgazeFloor( instance.getCustomVar( P::FloorNumber ) );
    const auto hp = boss ? 420 : finalGuard ? 300 : 100 + 25 * kills;
    auto guard = spawnEnemy( instance, room, P::FirstGuardLayout + kills, hp, boss );
    instance.setCustomVar( P::Guard, guard->getId() );
  }

  static void removeEnemy( InstanceContent& instance, uint32_t key )
  {
    const auto id = instance.getCustomVar( key );
    if( auto enemy = instance.getActiveBNpcByEntityId( id ) )
    {
      enemy->hateListClear();
      enemy->cancelSubActors();
      instance.removeActor( enemy );
    }
    instance.setCustomVar( key, 0 );
  }

  using Event = World::Palace::HazardEvent;

  // Tag only effects created by this trap. A pre-existing silence or pacification
  // must retain its own duration, even if the player leaves immediately.
  static constexpr uint16_t PalaceEffectSource = 561;
  template< typename Effect >
  static bool ownedEffect( Entity::Player& player, const Effect& effect )
  {
    return effect->getSrcActorId() == player.getId() && effect->getParam() == PalaceEffectSource;
  }

  static void removeImpeding( Entity::Player& player )
  {
    for( auto id : { 6u, 7u } )
      if( auto effect = player.getStatusEffectById( id ); effect && ownedEffect( player, effect ) )
        player.removeStatusEffect( effect->getSlot() );
  }

  // Solo encounter state belongs to this director, never to the shared script.
  enum : uint32_t { BossStep = 6000184, AimX, AimZ, WindTick, WindEnd };
  struct Attack
  {
    Event event;
    uint16_t action;
    uint32_t damage;
    const char* warning;
  };

  static void clearBoss( InstanceContent& floor )
  {
    namespace P = World::Palace;
    if( !P::deathgazeFloor( floor.getCustomVar( P::FloorNumber ) ) ) return;
#ifndef PALACE_TEST
    if( auto boss = floor.getActiveBNpcByEntityId( floor.getCustomVar( P::Guard ) ) )
      boss->removeFlag( Entity::TurningDisabled | Entity::AutoAttackDisabled );
#endif
    for( auto key : { BossStep, AimX, AimZ, WindTick, WindEnd } )
      floor.setCustomVar( key, 0 );
    for( auto key : { P::CastStart, P::CastEnd, P::AlertUntil } )
      floor.setCustomVar( key, 0 );
    for( const auto& [ id, player ] : floor.getPlayers() )
      if( player )
        for( auto status : { 9u, 235u } )
          if( auto effect = player->getStatusEffectById( status ); effect && ownedEffect( *player, effect ) )
            player->removeStatusEffect( effect->getSlot() );
  }

  static void updateBoss( InstanceContent& floor, const std::shared_ptr< Entity::Player >& player, uint64_t now )
  {
    namespace P = World::Palace;
    static constexpr Attack rotation[] = {
      { Event::Whipcrack, 6416, 6, "Whipcrack!" },
      { Event::Stormwind, 6417, 9, "Stormwind! Step out of the cone." },
      { Event::Bombination, 6418, 8, "Bombination! Get more than 6m from Deathgaze." },
      { Event::Lumisphere, 6419, 9, "Lumisphere! Move 6m away from your marked position." },
      { Event::Aeroblast, 6420, 6, "Aero Blast! Roomwide damage and Windburn." }
    };
    auto boss = floor.getActiveBNpcByEntityId( floor.getCustomVar( P::Guard ) );
    if( !boss || !boss->isAlive() || boss->getState() != Entity::BNpcState::Combat )
    {
      if( floor.getCustomVar( P::CastStart ) || floor.getCustomVar( P::CastEnd ) )
        clearBoss( floor );
      return;
    }
    const auto tick = floor.getCustomVar( WindTick );
    if( tick && now >= tick )
    {
      const auto end = floor.getCustomVar( WindEnd );
      floor.setCustomVar( WindTick, tick < end ? tick + 3000 : 0 );
      if( now < end + 3000 )
        player->takeDamage( P::incoming( floor, 2, now ) );
      if( !player->isAlive() ) return;
    }
    const auto start = floor.getCustomVar( P::CastStart );
    const auto end = floor.getCustomVar( P::CastEnd );
    if( !start && !end )
    {
      floor.setCustomVar( P::CastStart, now + 2000 );
      return;
    }
    if( now < start || now < end ) return;
    const auto step = floor.getCustomVar( BossStep ) % std::size( rotation );
    const auto& attack = rotation[ step ];
    auto alert = [&]( Event event ) {
      floor.setCustomVar( P::Alert, static_cast< uint32_t >( event ) );
      floor.setCustomVar( P::AlertUntil, now + 3000 );
    };
    const auto pos = player->getPos();
    const auto origin = boss->getPos();
    // Coordinates in this territory fit in [-1024,1024]. Preserve the aim
    // through the telegraph even when the target moves behind the caster.
    if( !end )
    {
      floor.setCustomVar( AimX, std::lround( ( pos.x + 1024.f ) * 1000 ) );
      floor.setCustomVar( AimZ, std::lround( ( pos.z + 1024.f ) * 1000 ) );
      floor.setCustomVar( P::CastStart, 0 );
      alert( attack.event );
      announce( floor, attack.warning );
    }
    const float x = floor.getCustomVar( AimX ) / 1000.f - 1024.f;
    const float z = floor.getCustomVar( AimZ ) / 1000.f - 1024.f;
    const float facing = std::atan2( x - origin.x, z - origin.z );
    const bool casting = !end && attack.event != Event::Whipcrack;
#ifndef PALACE_TEST
    const bool ground = attack.event == Event::Lumisphere;
    boss->setRot( facing );
    if( casting ) boss->setFlag( Entity::TurningDisabled | Entity::AutoAttackDisabled );
    else boss->removeFlag( Entity::TurningDisabled | Entity::AutoAttackDisabled );
    P::showBossAction( *player, boss->getId(), attack.action, casting, ground ? x : origin.x,
                       origin.y, ground ? z : origin.z, facing );
#endif
    if( casting )
    {
      floor.setCustomVar( P::CastEnd, now + 3000 );
      return;
    }
    floor.setCustomVar( P::CastEnd, 0 );
    floor.setCustomVar( P::CastStart, now + 3000 );
    floor.setCustomVar( BossStep, ( step + 1 ) % std::size( rotation ) );
    const float dx = pos.x - origin.x, dz = pos.z - origin.z;
    const float distance = std::hypot( dx, dz );
    if( ( attack.event == Event::Stormwind && ( distance > 12.f ||
          dx * std::sin( facing ) + dz * std::cos( facing ) < distance * 0.707107f ) ) ||
        ( attack.event == Event::Bombination && distance > 6.f ) ||
        ( attack.event == Event::Lumisphere && std::hypot( pos.x - x, pos.z - z ) > 6.f ) )
    {
      alert( Event::Dodged );
      return;
    }
    player->takeDamage( P::incoming( floor, attack.damage, now ) );
    if( !player->isAlive() ) return;
    auto debuff = [&]( uint32_t status, uint32_t duration ) {
      if( player->hasStatusEffect( status ) ) return;
      auto effect = StatusEffect::make_StatusEffect( status, player, player, duration, 3000 );
      effect->setParam( PalaceEffectSource );
      player->addStatusEffect( effect );
    };
    if( attack.event == Event::Bombination )
    {
      debuff( 9, 12000 );
      alert( Event::Slowed );
    }
    if( attack.event == Event::Aeroblast )
    {
      debuff( 235, 15000 );
      floor.setCustomVar( WindTick, now + 3000 );
      floor.setCustomVar( WindEnd, now + 15000 );
      alert( Event::Windburn );
    }
  }

  // The July 3.3 Palace groups start on their off timelines and do not
  // draw the individual symbols. Use the client's purple ground trap for
  // Sight. TrapKind still determines the effect when the player steps on it.
  static constexpr uint32_t SightMarker = 2001966;
  static constexpr uint32_t NearTraps = 6000193;
  static constexpr uint32_t MarkerSlot = 6000194;
  static std::string markerName( uint32_t layout )
  {
    return "PalaceTrap_" + std::to_string( layout );
  }

  static void removeHazards( InstanceContent& floor )
  {
    namespace P = World::Palace;
    clearBoss( floor );
    floor.setCustomVar( NearTraps, 0 );
    for( uint32_t i = 0; i < 2; ++i )
    {
      const auto layout = floor.getCustomVar( MarkerSlot + i );
      if( !layout ) continue;
      if( auto marker = floor.getEObjByName( markerName( layout ) ) )
        marker->setHidden( true );
      floor.setCustomVar( MarkerSlot + i, 0 );
    }
    removeEnemy( floor, P::Mimic );
    for( uint32_t i = 0; i < P::LureCount; ++i )
      removeEnemy( floor, P::Lure0 + i );
    for( const auto& [ id, player ] : floor.getPlayers() )
      if( player ) removeImpeding( *player );
  }

  static void updateHazards( InstanceContent& floor, const std::shared_ptr< Entity::Player >& player, uint64_t now )
  {
    namespace P = World::Palace;
    const auto route = floor.getCustomVar( P::Route );
    auto notify = [&]( Event event, const char* message, uint32_t source = 0 ) {
      floor.setCustomVar( P::Alert, static_cast< uint32_t >( event ) );
      floor.setCustomVar( P::AlertUntil, now + 4000 );
      announce( floor, message );
#ifndef PALACE_TEST
      P::showHazard( *player, source ? source : player->getId(), event );
#endif
    };

    // Both native interaction and chat consume the same coffer. Only the script creates actors.
    const auto pending = floor.getCustomVar( P::BronzePending );
    if( pending >= P::NormalCount && pending < P::CofferCount )
    {
      floor.setCustomVar( P::BronzePending, 0 );
      if( pending == floor.getCustomVar( P::MimicIndex ) )
      {
        auto mimic = spawnEnemy( floor, P::cofferPosition( route, pending ), P::MimicLayout, 110 );
        floor.setCustomVar( P::Mimic, mimic->getId() );
        floor.setCustomVar( P::CastStart, now + 3000 );
        mimic->aggro( player );
        notify( Event::Ambush, "A mimic springs from the bronze coffer!" );
      }
      else
      {
        player->heal( player->getMaxHp() / 2 );
        const auto count = floor.getCustomVar( P::Purity );
        if( count < P::MaxPomanders )
        {
          floor.setCustomVar( P::Purity, count + 1 );
          notify( Event::Potion, "A potion restores HP. You obtain a pomander of Purity." );
        }
        else
          notify( Event::Potion, "A potion restores HP. You already have three pomanders of Purity." );
      }
    }

    const auto wake = floor.getCustomVar( P::LureAt );
    for( uint32_t i = 0; i < P::LureCount; ++i )
    {
      const auto key = P::Lure0 + i;
      if( const auto id = floor.getCustomVar( key ) )
      {
        auto mob = floor.getActiveBNpcByEntityId( id );
        if( !mob || !mob->isAlive() )
          floor.setCustomVar( key, 0 );
        else if( wake && now >= wake )
          mob->aggro( player );
      }
    }
    if( wake && now >= wake ) floor.setCustomVar( P::LureAt, 0 );

    for( uint32_t i = 0; i < 2; ++i )
    {
      const auto bit = 1u << i;
      const auto triggered = floor.getCustomVar( P::Triggered );
      if( triggered & bit ) continue;
      const auto site = floor.getCustomVar( P::TrapSite0 + i );
      if( site >= P::TrapSiteCount ) continue;
      const auto trap = P::trapPosition( route, static_cast< uint32_t >( site ) );
      const auto type = floor.getCustomVar( P::TrapKind0 + i );
      auto within = [&]( const auto& pos, float radius ) {
        const float dx = pos.x - trap.x, dz = pos.z - trap.z;
        return std::abs( pos.y - trap.y ) <= 1.5f && dx * dx + dz * dz <= radius * radius;
      };
      const auto pos = player->getPos();
      const bool fired = within( pos, 1.5f );
      if( !fired && !floor.getCustomVar( P::SightActive ) ) continue;
      if( type >= static_cast< uint32_t >( P::TrapKind::Count ) ) continue;
      const auto layout = P::trapLayout( route, site );
      if( !fired )
      {
        if( !floor.getCustomVar( MarkerSlot + i ) )
        {
          const auto name = markerName( layout );
          // Spawn at the final position. A moving actor can leave its
          // ground effect behind. Reuse the same object on later visits.
          if( auto marker = floor.getEObjByName( name ) )
            marker->setHidden( false );
          else
            floor.addEObj( name, SightMarker, 0, layout, 4, { trap.x, trap.y, trap.z }, 1.3f, 0.f, 0 );
          floor.setCustomVar( MarkerSlot + i, layout );
        }
        // Give the old HUD's distance cue once on approach, including
        // when the trap is behind the camera or effects are disabled.
        const auto nearMask = floor.getCustomVar( NearTraps );
        if( !( nearMask & bit ) && within( pos, 15.f ) )
        {
          floor.setCustomVar( NearTraps, nearMask | bit );
          announce( floor, "Sight reveals an armed trap " + P::directionTo( trap, pos.x, pos.z, 1 ) + "." );
        }
        else if( ( nearMask & bit ) && !within( pos, 18.f ) )
          floor.setCustomVar( NearTraps, nearMask & ~uint64_t( bit ) );
        continue;
      }
      floor.setCustomVar( P::Triggered, triggered | bit );
      if( auto marker = floor.getEObjByName( markerName( layout ) ) )
        marker->setHidden( true );
      floor.setCustomVar( MarkerSlot + i, 0 );
      const auto kind = static_cast< P::TrapKind >( type );
      if( kind == P::TrapKind::Luring )
      {
        // The three checked walkable sites in this room form a line around the trap.
        const auto first = site / P::SitesPerRoom * P::SitesPerRoom;
        for( uint32_t j = 0; j < P::LureCount; ++j )
        {
          auto mob = spawnEnemy( floor, P::trapPosition( route, first + j ), P::FirstLureLayout + j, 25 );
          floor.setCustomVar( P::Lure0 + j, mob->getId() );
        }
        floor.setCustomVar( P::LureAt, now + 3000 );
        notify( Event::Luring, "Luring trap! Three enemies will attack in 3 seconds." );
      }
      else if( kind == P::TrapKind::Weakness )
      {
        floor.setCustomVar( P::WeakUntil, now + 60000 );
        notify( Event::Weakness, "Enfeebled for 60s. Deal 20% less damage and take 20% more." );
      }
      else
      {
        if( kind == P::TrapKind::Mine )
          notify( Event::Mine, "The landmine is triggered!" );
        else if( kind == P::TrapKind::Impeding )
          notify( Event::Impeding, "Impeding trap! Silence and Pacification for 10s. You can still move and auto-attack." );
        else continue;
        auto blast = [&]( const auto& victim ) {
          if( !victim->isAlive() || !within( victim->getPos(), 5.f ) ) return;
          if( kind == P::TrapKind::Mine )
          {
            victim->takeDamage( static_cast< uint64_t >( victim->getHp() ) * 4 / 5 );
            return;
          }
          for( auto status : { 6u, 7u } )
          {
            if( victim->hasStatusEffect( status ) ) continue;
            auto effect = StatusEffect::make_StatusEffect( status, victim, victim, 10000, 1000 );
            effect->setParam( PalaceEffectSource );
            victim->addStatusEffect( effect );
          }
        };
        blast( player );
        constexpr uint32_t enemies[] = { P::Guard, P::Mimic, P::Lure0, P::Lure1, P::Lure2 };
        for( auto key : enemies )
          if( auto mob = floor.getActiveBNpcByEntityId( floor.getCustomVar( key ) ) )
            blast( mob );
      }
    }

    if( const auto id = floor.getCustomVar( P::Mimic ) )
    {
      auto mimic = floor.getActiveBNpcByEntityId( id );
      const auto start = floor.getCustomVar( P::CastStart );
      const auto end = floor.getCustomVar( P::CastEnd );
      if( !mimic || !mimic->isAlive() )
      {
        floor.setCustomVar( P::Mimic, 0 );
        floor.setCustomVar( P::CastStart, 0 );
        floor.setCustomVar( P::CastEnd, 0 );
        if( mimic ) notify( Event::Victory, "The mimic is defeated." );
      }
      else if( start && now >= start )
      {
        floor.setCustomVar( P::CastStart, 0 );
        floor.setCustomVar( P::CastEnd, now + 5000 );
        floor.setCustomVar( P::CastHp, mimic->getHp() );
        notify( Event::Casting, "Infatuation! Stun, silence or deal 25 damage within 5 seconds.", id );
      }
      else if( end )
      {
        if( mimic->hasStatusEffect( 2 ) || mimic->hasStatusEffect( 7 ) ||
            mimic->getHp() + 25 <= floor.getCustomVar( P::CastHp ) )
        {
          floor.setCustomVar( P::CastEnd, 0 );
          notify( Event::Interrupted, "Infatuation interrupted!", id );
        }
        else if( now >= end )
        {
          floor.setCustomVar( P::CastEnd, 0 );
          floor.setCustomVar( P::PoxUntil, now + 600000 );
          floor.setCustomVar( P::PoxTick, now + 3000 );
          notify( Event::Pox, "Accursed Pox! HP drains and cannot regenerate. Use !palace use purity.", id );
        }
      }
    }
    if( floor.getCustomVar( P::PoxUntil ) > now && floor.getCustomVar( P::PoxTick ) <= now )
    {
      floor.setCustomVar( P::PoxTick, now + 3000 );
      player->takeDamage( std::max< uint32_t >( 1, player->getMaxHp() / 100 ) );
    }
  }

public:
  ThePalaceoftheDeadFloors110() : Sapphire::ScriptAPI::InstanceContentScript( 60001 )
  { }

  void onInit( InstanceContent& instance ) override
  {
    if( !Common::isOfflineSession() )
    {
      auto wall = instance.addEObj( "sgvf_w_lvd_b0959", 2002872, 6324883, 6324884, 4,
                                    { -300.f, -0.000010f, -220.f }, 1.f, 0.f, 0 );
      wall->addCollisionBox( { -300.f, 2.499990f, -220.f }, 0.f, 7.5f, 4.f, 0.75f );
      return;
    }

    namespace P = World::Palace;
    auto route = std::uniform_int_distribution< uint32_t >( 0, P::RouteCount - 1 )( randomEngine() );
    instance.setCustomVar( P::Route, route );
    instance.setCustomVar( P::RouteBag, P::RouteMask & ~( 1u << route ) );
    openRoute( instance, route, 1 );
    for( uint32_t i = 0; i < P::CofferCount; ++i )
    {
      const auto pos = P::cofferPosition( route, i );
      // The first shared-group timeline displays the closed coffer.
      auto chest = instance.addEObj( P::cofferName( i ), P::cofferModel( i ), 0,
                                     P::FirstCofferLayout + i, 4, { pos.x, pos.y, pos.z }, 1.f, 0.f, 0 );
      chest->setAnimation( P::CofferClosed );
    }
    const auto& exit = P::target( route, P::GuardCount );
    // The standard free-standing dungeon exit has no room or wall binding.
    instance.addEObj( Passage, 2000139, 0, 6000104, 4, { exit.x, exit.y, exit.z }, 1.f, 0.f, 1 );
  }

  static void changeRoute( InstanceContent& instance, uint32_t number, bool retry )
  {
    namespace P = World::Palace;
    uint32_t remaining = retry ? 0 : instance.getCustomVar( P::RouteBag );
    const auto route = P::nextRoute( instance.getCustomVar( P::Route ), remaining, randomEngine() );
    instance.setCustomVar( P::RouteBag, remaining );
    instance.setCustomVar( P::Route, route );
    openRoute( instance, route, number );
    const auto& exit = P::target( route, P::objectiveCount( number ) );
    instance.getEObjByName( Passage )->setPos( { exit.x, exit.y, exit.z }, true );
    for( uint32_t i = 0; i < P::CofferCount; ++i )
    {
      auto chest = instance.getEObjByName( P::cofferName( i ) );
      const auto pos = P::cofferPosition( route, i );
      chest->setPos( { pos.x, pos.y, pos.z }, true );
      chest->setAnimation( P::CofferClosed );
      chest->setHidden( P::deathgazeFloor( number ) );
    }
  }

  static void restoreCoffers( InstanceContent& instance )
  {
    namespace P = World::Palace;
    for( uint32_t i = 0; i < P::CofferCount; ++i )
      if( auto chest = instance.getEObjByName( P::cofferName( i ) ) )
      {
        chest->setAnimation( P::CofferClosed );
        chest->setHidden( false );
      }
  }

  static void beginFloor( InstanceContent& instance, uint32_t number, bool retry )
  {
    namespace P = World::Palace;
    instance.setCustomVar( P::FloorNumber, number );
    instance.setCustomVar( P::CurrentRoom, 0 );
    if( !P::deathgazeFloor( number ) ) P::rollRewards( instance, randomEngine() );
    P::rollTraps( instance, randomEngine() );
    spawnGuard( instance );
    const auto route = instance.getCustomVar( P::Route );
    const auto& start = P::Rooms[ 0 ];
    const std::string prefix = retry ? "Retry: " : "";
    announce( instance, prefix + P::objective( route, 0, start.x, start.z, number ) +
                        ( P::deathgazeFloor( number ) ? " Avoid the marked attacks. Defeat the boss to unlock the checkpoint."
                          : P::checkpointFloor( number ) ? " Checkpoint floor! Defeat the elite final guard."
                          : " Target coffers to open them. Use Special Items for pomanders or !palace for directions." ) );
  }

  void onStateChange( InstanceContent& instance, InstanceContentState previous, InstanceContentState state ) override
  {
    namespace P = World::Palace;
    auto passage = instance.getEObjByName( Passage );
    if( !passage )
      return;

    if( state == InstanceContentState::DutyReset || state == InstanceContentState::Terminate )
    {
      removeEnemy( instance, P::Guard );
      removeHazards( instance );
      passage->setHidden( true );
      instance.setCustomVar( P::Kills, 0 );
      P::resetItems( instance );
      if( state == InstanceContentState::DutyReset && !instance.getCustomVar( P::SetStart ) )
        restoreCoffers( instance );
    }
    else if( state == InstanceContentState::DutyInProgress )
    {
      const auto setStart = instance.getCustomVar( P::SetStart );
      if( setStart && ( setStart > P::LastFloor || ( setStart - 1 ) % P::FloorsPerSet ) )
      {
        announce( instance, "Invalid Palace set. Use !palace leave to return." );
        return;
      }
      if( setStart && previous == InstanceContentState::DutyReset )
        changeRoute( instance, setStart, true );
      instance.setCustomVar( SaveOwner, 0 );
      for( const auto& [ id, player ] : instance.getPlayers() )
      {
        if( !player || !instance.isPlayerBound( id ) )
          continue;
        const auto character = player->getCharacterId();
        P::Ranks saved;
        if( P::loadRanks( P::progressDirectory(), character, saved ) &&
            ( !setStart || saved.checkpoint + 1 == setStart ) )
        {
          instance.setCustomVar( SaveOwner, character );
          instance.setCustomVar( P::SavedCheckpoint, saved.checkpoint );
          instance.setCustomVar( P::Arm, saved.arm );
          instance.setCustomVar( P::Armor, saved.armor );
          if( saved.arm || saved.armor )
            announce( instance, "Aetherpool restored: Arm +" + std::to_string( saved.arm ) +
                                ", Armor +" + std::to_string( saved.armor ) + ". Combat syncs each to +3." );
        }
        else
          announce( instance, "Cannot read aetherpool progress. This attempt will not save." );
        break;
      }
      if( setStart )
        announce( instance, "New paths on each floor. One timer for the set. Save at Floor " +
                            std::to_string( setStart + P::FloorsPerSet - 1 ) + ". A wipe restarts the set." );
      beginFloor( instance, setStart ? setStart : 1, previous == InstanceContentState::DutyReset );
    }
  }

  void onUpdate( InstanceContent& instance, uint64_t now ) override
  {
    namespace P = World::Palace;
    const auto state = instance.getState();
    if( ( state != InstanceContentState::DutyInProgress && state != InstanceContentState::DutyFinished ) ||
        !instance.getEObjByName( Passage ) )
      return;

    for( const auto& [ id, player ] : instance.getPlayers() )
    {
      if( !player || !instance.isPlayerBound( id ) || !player->isConnected() || !player->isLoadingComplete() ||
          player->hasCondition( Common::PlayerCondition::BetweenAreas ) )
        continue;
      if( !player->isAlive() )
      {
        if( instance.getCustomVar( P::CastStart ) || instance.getCustomVar( P::CastEnd ) )
          clearBoss( instance );
        continue;
      }

      auto kills = instance.getCustomVar( P::Kills );
      const auto number = static_cast< uint32_t >( instance.getCustomVar( P::FloorNumber ) );
      const auto route = instance.getCustomVar( P::Route );
      const auto count = P::objectiveCount( number );
      if( !number || number > P::LastFloor || route >= P::RouteCount || kills > count ) return;
      const auto pos = player->getPos();
      if( state == InstanceContentState::DutyInProgress )
      {
        updateHazards( instance, player, now );
        if( player->isAlive() && P::deathgazeFloor( number ) && kills < count )
          updateBoss( instance, player, now );
      }
      if( !player->isAlive() )
      {
        clearBoss( instance );
        return;
      }
      discoverRooms( instance, *player, route );
      if( state == InstanceContentState::DutyFinished )
        return;
      if( kills < count )
      {
        auto guard = instance.getActiveBNpcByEntityId( instance.getCustomVar( P::Guard ) );
        if( !guard )
        {
          // A despawn does not count as a defeat. Restore only the current guard.
          spawnGuard( instance );
          return;
        }
        if( guard->isAlive() && guard->getState() != Entity::BNpcState::JustDied &&
            guard->getState() != Entity::BNpcState::Dead )
          return;

        // BNpc owns the corpse until its normal fade and removal.
        instance.setCustomVar( P::Guard, 0 );
        instance.setCustomVar( P::Kills, ++kills );
        if( kills == count )
          instance.getEObjByName( Passage )->setHidden( false );
        else
          spawnGuard( instance );
        announce( instance, P::objective( route, kills, pos.x, pos.z, number ) );
        return;
      }

      const auto& exit = P::target( route, kills );
      const float dx = pos.x - exit.x, dy = pos.y - exit.y, dz = pos.z - exit.z;
      if( dx * dx + dy * dy + dz * dz <= P::GoalRadius * P::GoalRadius )
      {
        removeHazards( instance );
        const auto setStart = instance.getCustomVar( P::SetStart );
        if( setStart && !P::checkpointFloor( number ) )
        {
          // Reconfigure the destination before asking the client to load the entrance.
          instance.getEObjByName( Passage )->setHidden( true );
          P::resetFloor( instance );
          changeRoute( instance, number + 1, false );
          P::advanceToEntrance( *player );
          beginFloor( instance, number + 1, false );
          return;
        }
        const auto character = player->getCharacterId();
        const P::Ranks ranks{ static_cast< uint32_t >( instance.getCustomVar( P::Arm ) ),
                              static_cast< uint32_t >( instance.getCustomVar( P::Armor ) ),
                              setStart ? number : static_cast< uint32_t >( instance.getCustomVar( P::SavedCheckpoint ) ) };
        const bool saved = character && instance.getCustomVar( SaveOwner ) == character &&
                           P::saveRanks( P::progressDirectory(), character, ranks );
        const std::string result = !saved ? "Could not save progress." :
                                   setStart ? "Checkpoint and aetherpool saved." : "Aetherpool saved.";
        announce( instance, "Floor " + std::to_string( number ) + " cleared! " + result + " Returning in 10 seconds." );
        instance.setState( InstanceContentState::DutyFinished );
      }
      return;
    }
  }

  void onLeaveTerritory( InstanceContent& instance, Entity::Player& player ) override
  {
    if( instance.getEObjByName( Passage ) )
    {
      removeEnemy( instance, World::Palace::Guard );
      removeImpeding( player );
      removeHazards( instance );
      World::Palace::resetItems( instance );
    }
  }
};

EXPOSE_SCRIPT( ThePalaceoftheDeadFloors110 );
