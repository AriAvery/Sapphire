#include "TestSuites.h"

#include <xiv_offline/CompanionNavigation.h>
#include <Encounter/Encounter.h>
#include <AI/Controller/Controller.h>
#include <AI/Fsm/StateRetreat.h>
#include <AI/Fsm/StateCombat.h>
#include <AI/Fsm/StateResumePath.h>
#include <Manager/TerritoryMgr.h>
#include <Territory/Territory.h>
#include <Service.h>
#include <Logging/Logger.h>
#include <Util/UtilMath.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>

using namespace Sapphire;
using namespace Sapphire::World;

namespace Sapphire::World
{
  class CompanionNavigationTest
  {
    using Position = CompanionNavigation::Position;
    using Agent = CompanionNavigation::Agent;
    static constexpr float companionRadius = CompanionNavigation::companionRadius;

  public:
    static bool run( std::shared_ptr< Common::Navi::NaviProvider > pProvider, Position& start );
  };
}// namespace Sapphire::World

bool CompanionNavigationTest::run( std::shared_ptr< Common::Navi::NaviProvider > pProvider, Position& start )
{
  Encounter::Encounter::Polygon polygon;
  polygon.minY = -1.f;
  polygon.maxY = 1.f;
  polygon.points = { {0,0}, {8,0}, {8,4}, {4,4}, {4,8}, {0,8} };
  polygon.holes = { { {1,1}, {2,1}, {2,2}, {1,2} } };
  if( !polygon.contains( { 0, 0, 4 } ) || !polygon.contains( { 3, 0, 6 } ) ||
      polygon.contains( { 6, 0, 6 } ) || polygon.contains( { 3, 2, 6 } ) || polygon.contains( { 1.5f, 0, 1.5f } ) )
    return false;

  // Make staggered departures reproducible for this mesh traversal.
  Common::Service< Common::Random::RNGMgr >::ref().getRNGEngine()->seed( 330 );
  CompanionNavigation crowd( pProvider );
  using Region = CompanionNavigation::Region;
  crowd.setActorId( 0, 123 );
  crowd.setRegions( { { Region::Rule::StayInside, {}, 5.f }, { Region::Rule::StayOutside, {}, 2.f, 123 } } );
  if( crowd.unsafe( {}, 0 ) || !crowd.unsafe( {}, 1 ) || crowd.unsafe( { 3, 0, 0 }, 1 ) ||
      !crowd.unsafe( { 6, 0, 0 }, 0 ) )
    return false;
  if( !crowd.entersHazard( { -3, 0, 0 }, { 3, 0, 0 }, 1 ) ||
      crowd.entersHazard( { -3, 0, 0 }, { 3, 0, 0 }, 0 ) ||
      crowd.entersHazard( {}, { 3, 0, 0 }, 1 ) ||
      !crowd.entersHazard( {}, { 6, 0, 0 }, 1 ) )
    return false;
  // Inside the safe ring and within stopping distance, but the outer
  // clearance sample still overlaps it. A healer must resume casting.
  crowd.m_agents[ 0 ].evading = true;
  crowd.m_agents[ 0 ].escape = { 4.5f, 0, 0 };
  if( crowd.planEscape( 0, { 4.7f, 0, 0 } ) || crowd.m_agents[ 0 ].evading )
    return false;
  crowd.setRegions( { { Region::Rule::StayOutside, {}, 2.f }, { Region::Rule::StayOutside, { 3, 0, 0 }, 1.f } } );
  if( !crowd.entersHazard( {}, { 5, 0, 0 }, 0 ) || crowd.entersHazard( {}, { -5, 0, 0 }, 0 ) )
    return false;
  crowd.setRegions( {} );

  if( !crowd.m_ready )
    return false;
  if( pProvider->getInternalName() == "f1f1" )
  {
    // Central Shroud, near layout 1408325. The route crosses the edge of
    // the initial floor search while the actual ground rises gradually.
    const Position slope[]{
            { 106.555f, 16.1973f, -262.986f },
            { 106.909f, 16.5216f, -263.555f },
            { 107.322f, 16.6717f, -264.076f },
            { 107.741f, 16.7055f, -264.592f },
            { 108.164f, 16.7390f, -265.105f },
            { 108.587f, 16.7726f, -265.620f },
            { 109.013f, 16.8059f, -266.131f },
    };
    Agent agent{};
    Position floor{};
    for( const auto& surface : slope )
    {
      const auto previous = floor;
      const bool first = !agent.hasPosition;
      if( !crowd.followGround( agent, surface, floor ) || floor.x != surface.x || floor.z != surface.z ||
          ( !first && std::abs( floor.y - previous.y ) > 0.25f ) )
        return false;
    }
    Logger::info( "Central Shroud slope traversal passed" );
  }
  // Pick two nearby points connected by a detour, with a blocked direct route.
  const bool oldGridania = pProvider->getInternalName() == "f1t2";
  const float center[]{ oldGridania ? -115.f : 0.f, 0.f, oldGridania ? -137.f : 0.f };
  const float extent[]{ 60, 80, 60 };
  float a[ 3 ]{};
  float b[ 3 ]{};
  dtPolyRef first = 0;
  dtPolyRef last = 0;
  dtPolyRef path[ 128 ];
  if( dtStatusFailed( crowd.m_query.findNearestPoly( center, extent, &crowd.m_filter, &first, a ) ) || !first )
    return false;
  start = { a[ 0 ], a[ 1 ], a[ 2 ] };
  Position end{};
  bool found = false;
  for( int j = 0; j < 120 && !found; ++j )
  {
    const float angle = j * 2.39996323f;
    float radius = 14.f + static_cast< float >( j % 15 );
    const float candidate[]{ a[ 0 ] + radius * std::sin( angle ), a[ 1 ], a[ 2 ] + radius * std::cos( angle ) };
    float box[]{ 1.f, 6.f, 1.f };
    if( dtStatusFailed( crowd.m_query.findNearestPoly( candidate, box, &crowd.m_filter, &last, b ) ) || !last )
      continue;
    end = { b[ 0 ], b[ 1 ], b[ 2 ] };
    if( crowd.hasClearPath( start, end ) )
      continue;
    int count = 0;
    found = dtStatusSucceed( crowd.m_query.findPath( first, last, a, b, &crowd.m_filter, path, &count, 128 ) ) &&
            count > 1 && path[ count - 1 ] == last;
  }
  if( !found )
  {
    Logger::error( "No test detour on mesh" );
    return false;
  }
  Logger::info( "Testing detour from ({},{},{}) to ({},{},{})", a[ 0 ], a[ 1 ], a[ 2 ], b[ 0 ], b[ 1 ], b[ 2 ] );
  std::array< Position, Common::OfflineRoster::suggestions.size() > positions{};
  for( size_t i = 0; i < positions.size(); ++i )
  {
    if( !crowd.step( i, 0, start, start, 0.f, positions[ i ] ) )
      return false;
  }

  size_t grounded = 0;
  float maxCorrection = 0.f;
  for( int tick = 1; tick <= 300; ++tick )
  {
    crowd.advance( 0.05f );
    for( size_t i = 0; i < positions.size(); ++i )
    {
      auto prev = positions[ i ];
      Position projected{};
      if( !crowd.step( i, tick * 50, end, end, 0.f, positions[ i ] ) ||
          Common::Util::distance( positions[ i ], prev ) > 1.f || !crowd.project( positions[ i ], projected ) )
        return false;
      const auto& pos = positions[ i ];
      float height = projected.y;
      if( crowd.m_ground.getHeight( projected.x, projected.y, projected.z, height ) )
      {
        ++grounded;
        maxCorrection = std::max( maxCorrection, std::abs( height - projected.y ) );
      }
      if( std::abs( pos.y - height ) > 0.01f )
        return false;
    }
  }
  for( size_t i = 0; i < positions.size(); ++i )
  {
    if( Common::Util::distance( positions[ i ], end ) > 5.f || !crowd.hasLineOfSight( positions[ i ], end ) )
    {
      Logger::error( "Companion {} stopped {} from navigation test goal", i + 1,
                     Common::Util::distance( positions[ i ], end ) );
      return false;
    }
    for( size_t j = 0; j < i; ++j )
    {
      if( Common::Util::distance( positions[ i ], positions[ j ] ) < 0.6f )
        return false;
    }

    int id = crowd.m_agents[ i ].id;
    crowd.remove( i );
    if( crowd.m_pCrowd->getAgent( id )->active )
      return false;
  }
  Logger::info( "Seven companions navigated around a blocked line of sight and regrouped. "
                "{} collision samples, maximum height correction {}.",
                grounded, maxCorrection );
  if( grounded != positions.size() * 300 )
    return false;
  if( pProvider->getInternalName() == "f1f1" )
  {
    // Find open terrain on the installed mesh and exercise both backing off and closing in.
    Position centerPoint{};
    Position approach{};
    bool open = false;
    for( int i = 0; i < 128 && !open; ++i )
    {
      float sample[]{ start.x + ( i % 16 - 8 ) * 10.f, start.y, start.z + ( i / 16 - 4 ) * 10.f };
      if( dtStatusFailed( crowd.m_query.findNearestPoly( sample, extent, &crowd.m_filter, &first, a ) ) || !first )
        continue;
      centerPoint = { a[ 0 ], a[ 1 ], a[ 2 ] };
      Position goal{};
      open = crowd.chooseGoal( 0, centerPoint, centerPoint, centerPoint, 26.5f, goal ) &&
             Common::Util::distance( goal, centerPoint ) > 25.f &&
             crowd.chooseGoal( 0, centerPoint, centerPoint, centerPoint, 14.f, approach ) &&
             Common::Util::distance( approach, centerPoint ) > 13.f &&
             crowd.hasClearPath( centerPoint, approach ) && pProvider->visible( centerPoint, approach ) &&
             pProvider->hasLineOfSight( centerPoint, approach, true );
    }
    if( !open )
      return false;
    uint64_t time = 0;
    Common::OfflineRoster::Member archer{ 5, 1, true, "Range Test" };
    for( auto range : { Common::OfflineRoster::Mid, Common::OfflineRoster::Max, Common::OfflineRoster::Close } )
    {
      archer.targetRange = range;
      const auto requested = Common::OfflineRoster::targetDistance( archer );
      for( int tick = 0; tick < 240; ++tick )
      {
        crowd.advance( 0.05f );
        time += 50;
        if( !crowd.step( 0, time, centerPoint, centerPoint, requested, positions[ 0 ] ) )
          return false;
      }
      const float actual = Common::Util::distance( positions[ 0 ], centerPoint );
      Logger::info( "Companion target distance requested {}, reached {} at ({}, {}, {}) from ({}, {}, {})",
                    requested, actual, positions[ 0 ].x, positions[ 0 ].y, positions[ 0 ].z,
                    centerPoint.x, centerPoint.y, centerPoint.z );
      if( std::abs( actual - requested ) > 1.5f || !crowd.hasLineOfSight( positions[ 0 ], centerPoint ) )
        return false;
    }
    crowd.remove( 0 );

    // Put a second monster across the direct approach to a large melee target.
    // Both are real agents in the territory crowd, independent of the party.
    Position middle{};
    if( !crowd.project( { ( centerPoint.x + approach.x ) * 0.5f, ( centerPoint.y + approach.y ) * 0.5f,
                          ( centerPoint.z + approach.z ) * 0.5f },
                        middle ) )
      return false;
    // Exercise live Detour tile replacement, not just query-filter bit masks.
    using namespace Common::Navi;
    const Position half{ 1.4f, 4.f, 1.4f };
    dtObstacleRef gate{};
    const auto checkGate = [&]( Surface kind, bool walk, bool sight ) {
      if( !pProvider->toggleBox( gate, middle, half, 0.35f, true, kind, 42 ) || !gate )
        return false;
      pProvider->update( 0.05f );
      const auto revision = pProvider->revision();
      const auto original = gate;
      if( !pProvider->toggleBox( gate, middle, half, 0.35f, true, kind, 42 ) )
        return false;
      pProvider->update( 0.05f );
      const bool clear = crowd.hasClearPath( centerPoint, approach );
      const bool visible = crowd.hasLineOfSight( centerPoint, approach );
      if( gate != original || revision != pProvider->revision() || clear != walk || visible != sight ||
          !crowd.hasLineOfSight( centerPoint, approach, 42 ) || !pProvider->hasLineOfSight( centerPoint, approach, true ) )
      {
        Logger::error( "Barrier {} expected walk={} sight={}, observed walk={} sight={} owner={} ray={} stable={}",
                       static_cast< int >( kind ), walk, sight, clear, visible,
                       crowd.hasLineOfSight( centerPoint, approach, 42 ),
                       pProvider->hasLineOfSight( centerPoint, approach, true ),
                       gate == original && revision == pProvider->revision() );
        return false;
      }
      return true;
    };
    if( !checkGate( Surface::Door, false, false ) || !checkGate( Surface::SightOnly, true, false ) ||
        !checkGate( Surface::MovementOnly, false, true ) || !checkGate( Surface::ArenaSeal, false, false ) ||
        !checkGate( Surface::Slow, true, true ) || !checkGate( Surface::Hazard, true, true ) ||
        !pProvider->toggleBox( gate, middle, half, 0.f, false ) || gate )
      return false;
    pProvider->update( 0.05f );
    if( !crowd.hasClearPath( centerPoint, approach ) || !crowd.hasLineOfSight( centerPoint, approach ) )
      return false;
    if( !pProvider->toggleObstacle( gate, middle, 1.f, 3.f, true ) ||
        pProvider->visible( centerPoint, approach ) ||
        !pProvider->visible( { centerPoint.x, middle.y + 6.f, centerPoint.z }, { approach.x, middle.y + 6.f, approach.z } ) ||
        !pProvider->toggleObstacle( gate, middle, 1.f, 3.f, false ) )
      return false;
    pProvider->update( 0.05f );
    // A one-shot walk must survive a tile rebuild even if there is no
    // follow controller to repeat the order on the next frame.
    CompanionNavigation walker( pProvider );
    Position walking{}, destination{};
    if( !walker.place( 0, centerPoint, centerPoint, walking ) ||
        !walker.walkTo( 0, approach, 6.f, destination ) ||
        !pProvider->toggleBox( gate, middle, half, 0.f, true, Surface::SightOnly ) )
      return false;
    pProvider->update( 0.05f );
    for( int step = 1; step <= 60; ++step )
    {
      walker.update( step * 100, {} );
      if( !walker.sample( 0, walking ) )
        return false;
    }
    if( Common::Util::distance( walking, destination ) > 0.9f ||
        !pProvider->toggleBox( gate, middle, half, 0.f, false ) )
    {
      Logger::error( "Companion lost its walk destination during a sight change" );
      return false;
    }
    pProvider->update( 0.05f );
    Logger::info( "Live navigation gate, arena seal, cost, cylinder, owner and sight filters passed" );

    constexpr float bossRadius = 4.f;
    constexpr float otherRadius = 1.f;
    const auto boss = pProvider->addAgent( centerPoint, bossRadius, 7.5f );
    const auto other = pProvider->addAgent( middle, otherRadius, 7.5f );
    if( boss < 0 || other < 0 )
      return false;
    const auto bossPos = pProvider->getAgentPos( boss );
    const auto otherPos = pProvider->getAgentPos( other );
    bool clear = true;
    std::set< int > departures;
    std::array< bool, Common::OfflineRoster::suggestions.size() > departed{};
    for( int tick = 0; tick < 160 && clear; ++tick )
    {
      time += 100;
      pProvider->update( 0.1f );
      crowd.update( time, { { bossPos, bossRadius }, { otherPos, otherRadius } } );
      for( size_t i = 0; i < positions.size(); ++i )
      {
        auto& pos = positions[ i ];
        if( !crowd.step( i, time, approach, bossPos, 1.8f, pos, 0, bossRadius ) ||
            std::hypot( pos.x - bossPos.x, pos.z - bossPos.z ) < bossRadius + companionRadius ||
            std::hypot( pos.x - otherPos.x, pos.z - otherPos.z ) < otherRadius + companionRadius )
        {
          Logger::error( "Companion {} entered an occupied hitbox on tick {}", i + 1, tick );
          clear = false;
          break;
        }
        if( !departed[ i ] && crowd.m_agents[ i ].moving )
        {
          departed[ i ] = true;
          departures.insert( tick );
        }
      }
      if( Common::Util::distance( bossPos, pProvider->getAgentPos( boss ) ) > 0.01f ||
          Common::Util::distance( otherPos, pProvider->getAgentPos( other ) ) > 0.01f )
      {
        Logger::error( "A companion displaced a territory agent" );
        clear = false;
      }
    }
    pProvider->removeAgent( boss );
    pProvider->removeAgent( other );
    if( !clear || std::find( departed.begin(), departed.end(), false ) != departed.end() ||
        departures.size() != 4 || *departures.rbegin() > 3 )
    {
      Logger::error( "Party approach used {} distinct departure ticks", departures.size() );
      return false;
    }
    Logger::info( "Companions started moving over {} distinct party updates", departures.size() );
    for( const auto& pos : positions )
    {
      const auto gap = Common::Util::distance( pos, bossPos ) - bossRadius;
      if( gap > 4.f || !crowd.hasLineOfSight( pos, bossPos ) )
      {
        Logger::error( "Companion stopped {} from the target hitbox at ({}, {}, {})", gap, pos.x, pos.y, pos.z );
        return false;
      }
    }
    Logger::info( "Seven companions reached melee range without overlapping or moving either monster" );

    // Introduce a blocker after the companion has already committed to a clear path.
    for( size_t i = 0; i < positions.size(); ++i )
      crowd.remove( i );
    crowd.update( time += 100, { { bossPos, bossRadius } } );
    Position pos{};
    for( int tick = 0; tick < 4 && !crowd.m_agents[ 0 ].moving; ++tick )
    {
      if( tick )
        crowd.update( time += 100, { { bossPos, bossRadius } } );
      if( !crowd.step( 0, time, approach, bossPos, 1.8f, pos, 0, bossRadius ) )
        return false;
    }
    if( !crowd.m_agents[ 0 ].moving )
      return false;
    const auto goal = crowd.m_agents[ 0 ].goal;
    const Position blocker{ ( pos.x + goal.x ) * 0.5f, ( pos.y + goal.y ) * 0.5f, ( pos.z + goal.z ) * 0.5f };
    for( int tick = 0; tick < 160; ++tick )
    {
      time += 100;
      crowd.update( time, { { bossPos, bossRadius }, { blocker, otherRadius } } );
      if( !crowd.step( 0, time, approach, bossPos, 1.8f, pos, 0, bossRadius ) ||
          std::hypot( pos.x - blocker.x, pos.z - blocker.z ) < otherRadius + companionRadius )
        return false;
    }
    if( Common::Util::distance( pos, bossPos ) > bossRadius + 4.f )
      return false;
    Logger::info( "Companion avoided a monster entering its planned route" );

    // The first boss can be backed against a cliff. Find a second site
    // with an unobstructed melee ring to test circling the target.
    crowd.remove( 0 );
    Position arena{};
    Position leader{};
    bool found = false;
    for( int i = 0; i < 256 && !found; ++i )
    {
      float sample[]{ start.x + ( i % 16 - 8 ) * 10.f, start.y, start.z + ( i / 16 - 8 ) * 10.f };
      if( dtStatusFailed( crowd.m_query.findNearestPoly( sample, extent, &crowd.m_filter, &first, a ) ) || !first )
        continue;
      arena = { a[ 0 ], a[ 1 ], a[ 2 ] };
      found = crowd.project( { arena.x, arena.y, arena.z + 10.f }, leader ) && crowd.hasLineOfSight( arena, leader );
      for( int step = 0; step < 18 && found; ++step )
      {
        const auto angle = step * 0.34906585f;
        Position candidate{ arena.x + 5.8f * std::sin( angle ), arena.y, arena.z + 5.8f * std::cos( angle ) };
        Position floor{};
        found = crowd.project( candidate, floor ) && crowd.hasLineOfSight( arena, floor ) &&
                crowd.hasLineOfSight( floor, arena );
      }
    }
    if( !found )
    {
      Logger::error( "No open area for tank positioning test" );
      return false;
    }
    for( int tick = 0; tick < 140; ++tick )
    {
      time += 100;
      crowd.update( time, { { arena, bossRadius } } );
      if( !crowd.step( 0, time, leader, arena, 1.8f, pos, 0, bossRadius, true ) ||
          Common::Util::distance( pos, arena ) < bossRadius + companionRadius )
        return false;
    }
    if( pos.z > arena.z - bossRadius || Common::Util::distance( pos, arena ) > bossRadius + 4.f )
    {
      Logger::error( "Tank failed to round the large target, offset {}, gap {}", pos.z - arena.z,
                     Common::Util::distance( pos, arena ) - bossRadius );
      return false;
    }
    Logger::info( "Tank rounded the hitbox and held the enemy facing away from the party" );
  }
  return true;
}

namespace
{
  bool testEnemyRecovery( Manager::TerritoryMgr& mgr )
  {
    auto zone = mgr.getTerritoryByTypeId( 140 );
    if( !zone )
      zone = mgr.createTerritoryInstance( 140 );
    auto nav = zone ? zone->getNaviProvider() : nullptr;
    if( !nav )
    {
      Logger::error( "Missing Western Thanalan navigation. Run Options > Build navigation." );
      return false;
    }

    // Legacy navigation receipts can be valid without the wall triangles this test exercises.
    const auto& map = nav->getInternalName();
    const auto sight = std::filesystem::path( nav->getNaviPath() ) / map / ( map + ".visibility" );
    if( !std::filesystem::is_regular_file( sight ) || !std::filesystem::file_size( sight ) )
    {
      Logger::error( "Missing {}. Run Options > Build navigation to upgrade the sight data.", sight.string() );
      return false;
    }
    if( nav->addAgent( { 5000.f, 80.f, 5000.f }, 0.5f ) != -1 )
      return false;

    // Even with the original layout, the fallback must find the side
    // visible from the spawn instead of projecting through the wall.
    const Common::Vector3 oldSpawn{ -118.171f, 56.4728f, 411.1815f };
    const auto agent = nav->addAgent( oldSpawn, 0.5f );
    if( !nav->isAgentNavigable( agent ) )
      return false;
    const auto safe = nav->getAgentPos( agent );
    nav->removeAgent( agent );
    if( !nav->visible( oldSpawn, safe ) || !nav->isPointReachable( { -119.f, 55.0456f, 409.f }, safe ) )
      return false;

    auto npc = zone->createBNpcFromLayoutId( 3949791, 100, Common::BNpcType::Enemy );
    if( !npc || !npc->getController() )
      return false;
    Entity::GameObjectPtr actor = npc;
    const auto home = npc->getSpawnPos();
    // A combatant losing its slot must reacquire it from its actual position.
    auto target = zone->createBNpcFromLayoutIdNoPush( 3949791, 100, Common::BNpcType::Enemy );
    if( !target )
      return false;
    target->setPos( { -121.f, 54.8909f, 410.f }, false );
    npc->hateListAdd( target, 1 );
    AI::Fsm::StateCombat combat;
    combat.onEnter( actor );
    nav->removeAgent( npc->getAgentId() );
    combat.onUpdate( actor, 2000 );
    const bool recovered = nav->isAgentNavigable( npc->getAgentId() ) &&
                           ( npc->getPos() - home ).lengthSq() < 0.01f;
    combat.onExit( actor );
    if( !recovered )
      return false;

    const Common::Vector3 island{ -116.f, 56.3946f, 411.f };
    auto checkReturn = [ & ]( AI::Fsm::State& state, bool missingAgent, Common::InvincibilityType immunity ) {
      nav->removeAgent( npc->getAgentId() );
      npc->setPos( island );
      if( !missingAgent )
        npc->setAgentId( nav->addAgent( island, npc->getRadius(), npc->getRunSpeed() ) );
      npc->setPathingActive( !missingAgent );
      if( nav->isAgentNavigable( npc->getAgentId() ) == missingAgent )
        return false;
      npc->setInvincibilityType( immunity );
      state.onEnter( actor );
      const auto hp = npc->getHp();
      npc->takeDamage( 1, false );
      if( npc->getHp() != hp )
        return false;
      for( uint64_t tick = 1000; tick <= 8000 && !npc->isRoamTargetReached(); tick += 1000 )
      {
        state.onUpdate( actor, tick );
        if( tick < 7000 && ( npc->isRoamTargetReached() || ( npc->getPos() - island ).lengthSq() > 0.01f ||
                             npc->getInvincibilityType() != Common::InvincibilityIgnoreDamage ) )
          return false;
      }
      if( !npc->isRoamTargetReached() || !nav->isAgentNavigable( npc->getAgentId() ) ||
          ( npc->getPos() - home ).lengthSq() > 0.01f ||
          ( nav->getAgentPos( npc->getAgentId() ) - home ).lengthSq() > 0.01f )
        return false;
      state.onExit( actor );
      return npc->getInvincibilityType() == immunity;
    };

    AI::Fsm::StateRetreat retreat;
    AI::Fsm::StateResumePath resume;
    bool ok = !nav->isPointReachable( island, home ) &&
              checkReturn( retreat, false, Common::InvincibilityNone );
    if( ok )
    {
      const auto hp = npc->getHp();
      npc->takeDamage( 1, false );
      ok = npc->getHp() + 1 == hp && checkReturn( retreat, true, Common::InvincibilityNone );
    }
    npc->getController()->getPath().m_points = { home };
    ok = ok && checkReturn( resume, false, Common::InvincibilityStayAlive ) &&
         checkReturn( resume, true, Common::InvincibilityNone );
    zone->removeActor( npc );
    if( ok )
      Logger::info( "Enemy navigation recovery passed for disconnected retreat, lost agent, damage and protected patrol" );
    return ok;
  }
}

bool Tests::testNavigation( Common::Vector3& start )
{
  auto& mgr = Common::Service< Manager::TerritoryMgr >::ref();
  if( !testEnemyRecovery( mgr ) )
  {
    Logger::error( "Enemy navigation recovery failed" );
    return false;
  }
  for( const auto type : { 132u, 148u } )
  {
    auto pZone = mgr.getTerritoryByTypeId( type );
    if( !pZone || !CompanionNavigationTest::run( pZone->getNaviProvider(), start ) )
      return false;
  }
  return true;
}
