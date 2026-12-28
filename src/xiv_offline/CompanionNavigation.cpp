#include "CompanionNavigation.h"
#include "Action/Action.h"

#include <Logging/Logger.h>
#include <Util/UtilMath.h>

#include <algorithm>
#include <cmath>
#include <utility>

using namespace Sapphire;
using namespace Sapphire::World;

CompanionNavigation::CompanionNavigation( std::shared_ptr< Common::Navi::NaviProvider > pProvider )
    : m_pNaviProvider( std::move( pProvider ) ), m_pCrowd( std::make_unique< dtCrowd >() )
{
  m_ready = m_pNaviProvider && m_pNaviProvider->hasNaviMesh() &&
            m_pNaviProvider->initCrowd( *m_pCrowd, static_cast< int >( m_agents.size() ), companionRadius ) &&
            dtStatusSucceed( m_query.init( m_pNaviProvider->getNavMesh(), 2048 ) );
  if( m_ready )
  {
    m_revision = m_pNaviProvider->revision();
    const auto& name = m_pNaviProvider->getInternalName();
    const auto path = std::filesystem::path( m_pNaviProvider->getNaviPath() ) / name / ( name + ".ground" );
    if( !m_ground.load( path ) )
      Logger::warn( "No ground collision for {}, using Detour heights", name );
  }
}

CompanionNavigation::Position CompanionNavigation::getPosition( int id ) const
{
  const auto* pos = m_pCrowd->getAgent( id )->npos;
  return { pos[ 0 ], pos[ 1 ], pos[ 2 ] };
}

float CompanionNavigation::getSpeed( size_t slot ) const
{
  const auto* pAgent = m_pCrowd->getAgent( m_agents[ slot ].id );
  if( !pAgent )
    return 0.f;
  // Keep publishing the fall speed even when gravity has no horizontal component.
  const float rise = pAgent->state == DT_CROWDAGENT_STATE_OFFMESH ? pAgent->vel[ 1 ] : 0.f;
  return std::sqrt( pAgent->vel[ 0 ] * pAgent->vel[ 0 ] + pAgent->vel[ 2 ] * pAgent->vel[ 2 ] + rise * rise );
}

bool CompanionNavigation::airborne( const Agent& agent ) const
{
  if( agent.id < 0 )
    return false;
  const auto* pAgent = m_pCrowd->getAgent( agent.id );
  return pAgent && pAgent->active && pAgent->state == DT_CROWDAGENT_STATE_OFFMESH;
}

bool CompanionNavigation::blocked( const Position& from, const Position& to ) const
{
  const float dx = to.x - from.x;
  const float dz = to.z - from.z;
  const float lengthSq = dx * dx + dz * dz;
  for( const auto& obstacle : m_obstacles )
  {
    // Test the whole step against the occupied disc on this floor.
    const float x = obstacle.center.x - from.x;
    const float z = obstacle.center.z - from.z;
    const float along = x * dx + z * dz;
    // If a moving monster has covered us, allow movement back out.
    if( lengthSq > 0.f && along <= 0.f )
      continue;
    const float t = lengthSq > 0.f ? std::min( along / lengthSq, 1.f ) : 0.f;
    const float gapX = x - t * dx;
    const float gapZ = z - t * dz;
    const float clearance = obstacle.radius + companionRadius + 0.15f;
    if( gapX * gapX + gapZ * gapZ < clearance * clearance &&
        std::abs( obstacle.center.y - ( from.y + t * ( to.y - from.y ) ) ) < 3.f )
      return true;
  }
  return false;
}

void CompanionNavigation::advance( float seconds )
{
  std::array< Position, Common::OfflineRoster::suggestions.size() > previous{};
  std::array< bool, Common::OfflineRoster::suggestions.size() > wasAirborne{};
  for( size_t i = 0; i < m_agents.size(); ++i )
  {
    if( m_agents[ i ].id >= 0 )
    {
      previous[ i ] = getPosition( m_agents[ i ].id );
      wasAirborne[ i ] = airborne( m_agents[ i ] );
    }
  }
  m_pCrowd->update( seconds, nullptr );
  for( size_t i = 0; i < m_agents.size(); ++i )
  {
    auto& agent = m_agents[ i ];
    if( agent.id < 0 )
      continue;
    if( agent.stopPending && !airborne( agent ) )
    {
      m_pCrowd->resetMoveTarget( agent.id );
      agent.stopPending = false;
    }
    if( agent.replan && !airborne( agent ) )
    {
      agent.replan = false;
      if( agent.moving )
      {
        Position goal{};
        const auto ref = project( agent.goal, goal );
        const float target[]{ goal.x, goal.y, goal.z };
        if( !ref || !m_pNaviProvider->isPointReachable( getPosition( agent.id ), goal ) ||
            !m_pCrowd->requestMoveTarget( agent.id, ref, target ) )
          stop( i );
      }
    }
    // Detour owns the whole falling arc, including its exact landing frame.
    if( wasAirborne[ i ] || airborne( agent ) )
      continue;
    const auto& from = previous[ i ];
    const auto to = getPosition( agent.id );
    const auto obstructed = [&]( const Position& point ) {
      return blocked( from, point ) || entersHazard( from, point, i );
    };
    if( ( from.x == to.x && from.z == to.z ) || !obstructed( to ) )
      continue;

    // Try short turns to either side. Move the corridor as well as the actor so
    // the next steering step starts on the same walkable floor.
    auto* pAgent = m_pCrowd->getEditableAgent( agent.id );
    const float dx = to.x - from.x;
    const float dz = to.z - from.z;
    const float stride = std::hypot( dx, dz );
    const float heading = std::atan2( dx, dz );
    for( int turn : { 1, -1, 2, -2, 3, -3, 4, -4 } )
    {
      const float angle = heading + turn * 0.52359878f;
      Position candidate{ from.x + stride * std::sin( angle ), from.y, from.z + stride * std::cos( angle ) };
      if( obstructed( candidate ) || !hasClearPath( from, candidate ) )
        continue;
      const float desired[]{ candidate.x, candidate.y, candidate.z };
      if( pAgent->corridor.movePosition( desired, &m_query, &m_filter ) )
      {
        std::copy_n( pAgent->corridor.getPos(), 3, pAgent->npos );
        if( !obstructed( getPosition( agent.id ) ) )
          break;
      }
    }
    if( obstructed( getPosition( agent.id ) ) )
    {
      const float origin[]{ from.x, from.y, from.z };
      pAgent->corridor.movePosition( origin, &m_query, &m_filter );
      std::copy_n( pAgent->corridor.getPos(), 3, pAgent->npos );
    }
    pAgent->vel[ 0 ] = ( pAgent->npos[ 0 ] - from.x ) / seconds;
    pAgent->vel[ 2 ] = ( pAgent->npos[ 2 ] - from.z ) / seconds;
  }
}

bool CompanionNavigation::unsafe( const Position& position, size_t slot ) const
{
  for( const auto& region : m_regions )
  {
    if( region.marked && region.marked == m_actorIds[ slot ] )
      continue;
    if( region.onlyActor && region.onlyActor != m_actorIds[ slot ] )
      continue;
    if( region.rule == Region::Rule::BreakSight )
    {
      if( hasLineOfSight( region.center, position ) )
        return true;
      continue;
    }
    const auto offset = position - region.center;
    const bool inside = region.contains ? region.contains( position ) :
                        offset.x * offset.x + offset.z * offset.z < region.radius * region.radius;
    if( inside != ( region.rule == Region::Rule::StayInside ) )
      return true;
  }
  for( const auto& hazard : m_hazards )
  {
    auto pAction = hazard.lock();
    if( pAction && pAction->coversPosition( position ) )
      return true;
  }
  return false;
}

// Leaving one telegraph must not allow a shortcut across a different one.
bool CompanionNavigation::entersHazard( const Position& from, const Position& to, size_t slot ) const
{
  for( const auto& region : m_regions )
  {
    if( region.marked && region.marked == m_actorIds[ slot ] )
      continue;
    if( region.onlyActor && region.onlyActor != m_actorIds[ slot ] )
      continue;
    if( region.rule == Region::Rule::BreakSight )
    {
      if( !hasLineOfSight( region.center, from ) && hasLineOfSight( region.center, to ) )
        return true;
      continue;
    }
    if( region.contains )
    {
      if( region.contains( from ) && ( !region.contains( to ) || !region.contains( ( from + to ) / 2.f ) ) )
        return true;
      continue;
    }

    const float radiusSq = region.radius * region.radius;
    const auto offset = from - region.center;
    const auto squared = []( const Position& v ) { return v.x * v.x + v.z * v.z; };
    if( region.rule == Region::Rule::StayInside )
    {
      if( squared( offset ) < radiusSq && squared( to - region.center ) >= radiusSq )
        return true;
      continue;
    }
    const auto step = to - from;
    const float lengthSq = squared( step );
    if( !lengthSq || squared( offset ) < radiusSq )
      continue;
    const float t = std::clamp( -( offset.x * step.x + offset.z * step.z ) / lengthSq, 0.f, 1.f );
    if( squared( { offset.x + t * step.x, 0.f, offset.z + t * step.z } ) < radiusSq )
      return true;
  }

  for( const auto& hazard : m_hazards )
  {
    auto pAction = hazard.lock();
    if( !pAction || pAction->coversPosition( from ) )
      continue;

    const int steps = std::max( 1, static_cast< int >( std::ceil( Common::Util::distance( from, to ) ) ) );
    const auto delta = to - from;
    for( int i = 1; i <= steps; ++i )
    {
      const auto fraction = static_cast< float >( i ) / steps;
      if( pAction->coversPosition( { from.x + delta.x * fraction, from.y + delta.y * fraction, from.z + delta.z * fraction } ) )
        return true;
    }
  }
  return false;
}

bool CompanionNavigation::planEscape( size_t slot, const Position& position )
{
  auto& agent = m_agents[ slot ];
  const auto clear = [&]( const Position& floor ) {
    return !unsafe( floor, slot ) && !unsafe( { floor.x + 0.45f, floor.y, floor.z }, slot ) &&
           !unsafe( { floor.x - 0.45f, floor.y, floor.z }, slot ) && !unsafe( { floor.x, floor.y, floor.z + 0.45f }, slot ) &&
           !unsafe( { floor.x, floor.y, floor.z - 0.45f }, slot );
  };

  // A small assigned destination (Qarn's purification tile) can fall between
  // radial samples or beyond the search radius on the other side of the arena.
  if( agent.id >= 0 )
    for( const auto& region : m_regions )
    {
      if( !region.onlyActor || region.onlyActor != m_actorIds[ slot ] || region.rule != Region::Rule::StayInside ||
          Common::Util::distance( position, region.center ) <= region.radius )
        continue;
      Position floor{};
      if( project( region.center, floor ) && clear( floor ) && !blocked( position, floor ) &&
          !entersHazard( position, floor, slot ) && m_pNaviProvider->isPointReachable( position, floor ) )
      {
        agent.escape = floor;
        agent.evading = true;
        agent.nextPlan = 0;
        return true;
      }
    }

  if( agent.evading )
  {
    // Detour may stop just short of the escape point. Once safely inside
    // the boundary, the extra planning margin must not block casting forever.
    const bool arrived = Common::Util::distance( position, agent.escape ) < 0.5f && !unsafe( position, slot );
    if( !arrived && hasHazards() && !clear( position ) && clear( agent.escape ) &&
        !blocked( position, agent.escape ) && !entersHazard( position, agent.escape, slot ) &&
        hasClearPath( position, agent.escape ) )
      return true;
    agent.evading = false;
    stop( slot );
  }

  if( agent.id < 0 || !unsafe( position, slot ) )
    return false;

  // Only interrupt a cast if there is actually somewhere to go. A raid-wide
  // attack must not cause everyone to abandon their casts and run away.
  float best = 100.f;
  const int searchRadius = m_regions.empty() ? 14 : 30;
  for( int ring = 1; ring <= searchRadius && ring < best + 1.f; ++ring )
  {
    for( int j = 0; j < 20; ++j )
    {
      const auto angle = j * 0.31415927f + slot * 0.67f;
      Position candidate{ position.x + std::sin( angle ) * ring, position.y, position.z + std::cos( angle ) * ring };
      Position floor{};
      if( unsafe( candidate, slot ) || !project( candidate, floor ) || !clear( floor ) ||
          blocked( position, floor ) || entersHazard( position, floor, slot ) || !hasClearPath( position, floor ) )
        continue;
      float height = 0.f;
      if( !m_ground.empty() && !m_ground.getHeight( floor.x, floor.y, floor.z, height ) )
        continue;
      float score = Common::Util::distance( position, floor );
      for( const auto& other : m_agents )
      {
        if( &other != &agent && other.id >= 0 )
        {
          const auto occupied = other.evading ? other.escape : getPosition( other.id );
          score += std::max( 0.f, 1.4f - Common::Util::distance( occupied, floor ) ) * 2.f;
        }
      }
      if( score < best )
      {
        best = score;
        agent.escape = floor;
        agent.evading = true;
        agent.nextPlan = 0;
      }
    }
  }
  return agent.evading;
}

void CompanionNavigation::update( uint64_t tickCount, std::vector< Obstacle > obstacles,
                                  std::vector< std::weak_ptr< Action::Action > > hazards )
{
  if( m_ready && m_revision != m_pNaviProvider->revision() )
  {
    m_revision = m_pNaviProvider->revision();
    // Detour repairs invalid corridors during update. Resubmit the destination
    // using the new tile reference, including one-shot scripted walkTo routes.
    for( size_t i = 0; i < m_agents.size(); ++i )
    {
      auto& agent = m_agents[ i ];
      if( agent.id < 0 || !agent.moving )
        continue;
      agent.nextPlan = 0;
      if( airborne( agent ) )
      {
        agent.replan = true;
        continue;
      }
      agent.replan = false;
      Position goal{};
      const auto ref = project( agent.goal, goal );
      const float target[]{ goal.x, goal.y, goal.z };
      if( !ref || !m_pNaviProvider->isPointReachable( getPosition( agent.id ), goal ) ||
          !m_pCrowd->requestMoveTarget( agent.id, ref, target ) )
        stop( i );
    }
  }
  m_hazards = std::move( hazards );
  m_obstacles = std::move( obstacles );
  // Brake before the next crowd step if a new telegraph cuts across a path.
  for( size_t i = 0; i < m_agents.size() && hasHazards(); ++i )
  {
    const auto& agent = m_agents[ i ];
    if( agent.id >= 0 && agent.moving && !agent.evading && unsafe( agent.goal, i ) && !unsafe( getPosition( agent.id ), i ) )
      stop( i );
  }
  if( m_ready && m_lastUpdate && tickCount > m_lastUpdate )
  {
    // Bound catch-up after loading and integrate in at most 50 ms steps.
    const auto elapsed = std::min< uint64_t >( tickCount - m_lastUpdate, 250 );
    const auto steps = ( elapsed + 49 ) / 50;
    for( uint64_t i = 0; i < steps; ++i )
      advance( static_cast< float >( elapsed ) / ( 1000.f * steps ) );
  }
  m_lastUpdate = tickCount;
}

void CompanionNavigation::stop( size_t slot )
{
  auto& agent = m_agents[ slot ];
  if( agent.id >= 0 )
  {
    if( airborne( agent ) )
    {
      const auto* pAgent = m_pCrowd->getAgent( agent.id );
      agent.stopPending = agent.stopPending || agent.moving ||
                          ( pAgent && pAgent->targetState != DT_CROWDAGENT_TARGET_NONE );
    }
    else
    {
      if( agent.moving || agent.stopPending )
        m_pCrowd->resetMoveTarget( agent.id );
      agent.stopPending = false;
    }
  }
  agent.moving = false;
  agent.replan = false;
  agent.nextPlan = 0;
  agent.moveAt = 0;
}

void CompanionNavigation::remove( size_t slot )
{
  auto& agent = m_agents[ slot ];
  if( agent.id >= 0 )
    m_pCrowd->removeAgent( agent.id );
  agent = {};
}

dtPolyRef CompanionNavigation::project( const Position& point, Position& result ) const
{
  if( !m_ready )
    return 0;
  const float coordinates[]{ point.x, point.y, point.z };
  float nearest[ 3 ];
  // Keep the search local, especially on bridges, ramps and stacked floors.
  float extents[]{ 0.85f, 1.8f, 0.85f };
  dtPolyRef ref = 0;
  if( dtStatusFailed( m_query.findNearestPoly( coordinates, extents, &m_filter, &ref, nearest ) ) || !ref )
    return 0;
  result = { nearest[ 0 ], nearest[ 1 ], nearest[ 2 ] };
  if( std::abs( result.y - point.y ) > 1.8f || std::hypot( result.x - point.x, result.z - point.z ) > 0.85f )
    return 0;
  return ref;
}

bool CompanionNavigation::followGround( Agent& agent, const Position& surface, Position& position ) const
{
  position = surface;
  if( airborne( agent ) )
  {
    // Gravity, not the collision floor, controls the whole descent.
    agent.lastPosition = position;
    agent.hasPosition = true;
    return false;
  }
  if( m_ground.empty() )
    return true;

  // The simplified Detour surface can rise well above a continuous slope.
  // Prefer the floor under the route so we stay on top of raised walkways.
  // When the surface diverges, continue from the last floor across short steps.
  const auto& last = agent.lastPosition;
  const float travel = std::hypot( surface.x - last.x, surface.z - last.z );
  const bool nearby = agent.hasPosition && travel < 1.5f;
  float height = 0.f;
  bool supported = m_ground.getHeight( surface.x, surface.y, surface.z, height );
  if( !supported && nearby )
    supported = m_ground.getHeight( surface.x, last.y, surface.z, height ) && std::abs( height - surface.y ) < 2.f;

  if( supported )
    position.y = height;
  else if( nearby )
  {
    // Cross gaps in the collision data without snapping up to the navmesh.
    const float rise = travel * 1.5f;
    position.y = std::clamp( surface.y, last.y - rise, last.y + rise );
  }
  agent.lastPosition = position;
  agent.hasPosition = true;
  return supported;
}

bool CompanionNavigation::hasLineOfSight( const Position& start, const Position& end, uint32_t targetId ) const
{
  return m_ready && m_pNaviProvider->visible( start, end, targetId );
}

bool CompanionNavigation::hasClearPath( const Position& start, const Position& end ) const
{
  Position a{}, b{};
  auto ref = project( start, a );
  const auto endRef = project( end, b );
  if( !ref || !endRef )
    return false;
  float from[]{ a.x, a.y, a.z }, to[]{ b.x, b.y, b.z };
  dtPolyRef path[ 128 ];
  dtRaycastHit hit{};
  hit.path = path;
  hit.maxPath = 128;
  if( dtStatusFailed( m_query.raycast( ref, from, to, &m_filter, 0, &hit ) ) || !hit.pathCount )
    return false;
  // A ray to a polygon edge can stop a few rounding units short of 1.
  // Only accept that endpoint if the ray already reached the target polygon.
  const auto lastRef = path[ hit.pathCount - 1 ];
  if( hit.t < 1.f && ( lastRef != endRef || 1.f - hit.t > 1.e-6f ) )
    return false;
  // A Detour ray is 2D. Verify that it ended on the intended floor as well.
  float height = 0;
  return dtStatusSucceed( m_query.getPolyHeight( lastRef, to, &height ) ) &&
         std::abs( height - b.y ) < 0.8f;
}

bool CompanionNavigation::chooseGoal( size_t slot, const Position& anchor, const Position& from, const Position& owner,
                                      float targetDistance, Position& result ) const
{
  Position center{};
  if( !project( anchor, center ) )
    return false;
  // Prefer nearby floor on the approach side. Reserve space at other agents'
  // destinations so the crowd doesn't try to funnel everyone onto a single point.
  float best = 1.e9f;
  const bool combat = targetDistance > 0.f;
  const float targetRadius = combat ? m_agents[ slot ].targetRadius : 0.f;
  const float approach = combat ? std::atan2( owner.x - center.x, owner.z - center.z ) : 0.f;
  // Try the preferred radius first. In tight quarters work inward to a visible, supported floor.
  const int rings = targetDistance > 4.f ? 4 : 1;
  for( int j = 0; j < 18 * rings; ++j )
  {
    if( j && j % 18 == 0 && best < 1.e9f )
      break;
    const float angle = approach + ( j % 18 ) * ( combat && m_agents[ slot ].tanking ? 0.34906585f : 2.39996323f );
    const int ring = j % 3;
    float radius = 1.7f + ring * 0.85f;
    if( combat )
      radius = targetRadius + ( j >= 54 ? 2.f : targetDistance * ( 1.f - ( j / 18 ) * 0.33f ) );
    else if( m_agents[ slot ].spacing == 1 )
      radius = 1.25f + ring * 0.5f;
    else if( m_agents[ slot ].spacing == 2 )
      radius = 3.2f + ring * 0.95f;

    Position candidate{ center.x + std::sin( angle ) * radius, center.y, center.z + std::cos( angle ) * radius };
    Position floor{};
    if( !project( candidate, floor ) || Common::Util::distance( center, floor ) < targetRadius + 1.15f ||
        blocked( floor, floor ) || unsafe( floor, slot ) )
      continue;
    const bool lowerGoal = floor.y < from.y - 0.5f;
    if( combat && ( Common::Util::distance( center, floor ) > radius + 0.35f ||
                    Common::Util::distance( owner, floor ) > 29.f ) )
      continue;
    float score = Common::Util::distance( from, floor );
    // Replanning to the same point behind a crowded corner leaves an agent
    // permanently queued. Prefer another visible approach when progress stops.
    if( !combat && m_agents[ slot ].moving &&
        Common::Util::distance( center, m_agents[ slot ].anchor ) <= 0.8f &&
        Common::Util::distance( floor, m_agents[ slot ].goal ) < 1.f )
      score += 4.f;
    if( combat && m_agents[ slot ].tanking )
    {
      // Work around the hitbox in visible steps, facing the enemy away
      // from the leader through normal enmity and BNpc facing updates.
      if( blocked( from, floor ) ||
          ( !hasClearPath( from, floor ) &&
            ( !lowerGoal || !m_pNaviProvider->isPointReachable( from, floor ) ) ) )
        continue;
      const auto angleToFloor = std::atan2( floor.x - center.x, floor.z - center.z );
      score = score * 0.15f + ( 1.f + std::cos( angleToFloor - approach ) ) * radius * 2.f;
    }
    else
    {
      if( blocked( from, floor ) )
        score += 12.f;
      if( combat )
      {
        score += Common::Util::distance( owner, floor ) * 0.35f;
        const auto& agent = m_agents[ slot ];
        if( agent.facing != Action::Facing::Any && Action::facingFrom( center, agent.rotation, floor ) != agent.facing )
          score += 2.f * radius;
      }
    }
    for( size_t k = 0; k < m_agents.size(); ++k )
    {
      if( slot == k || m_agents[ k ].id < 0 )
        continue;
      auto& other = m_agents[ k ];
      auto occupied = other.moving ? other.goal : getPosition( other.id );
      score += std::max( 0.f, 1.65f - Common::Util::distance( occupied, floor ) ) * 6.f;
    }
    if( score >= best )
      continue;
    if( combat )
    {
      if( !hasLineOfSight( floor, anchor, m_agents[ slot ].focusId ) ||
          !m_pNaviProvider->isPointReachable( from, floor ) )
        continue;
    }
    else
    {
      // Validate the formation on the leader's floor separately from
      // the directed approach. Never choose a slot across a ledge from them.
      if( !hasClearPath( center, floor ) || !hasClearPath( floor, center ) ||
          ( lowerGoal && !m_pNaviProvider->isPointReachable( from, floor ) ) )
        continue;
    }
    // Avoid parking on the simplified edge of a polygon above a gap.
    float height = 0.f;
    if( !m_ground.empty() && !m_ground.getHeight( floor.x, floor.y, floor.z, height ) )
      continue;
    best = score;
    result = floor;
  }
  if( best < 1.e9f )
    return true;
  // Only fall back to the leader's position if the floor there is free.
  if( combat || blocked( center, center ) || unsafe( center, slot ) )
    return false;
  if( center.y < from.y - 0.5f && !m_pNaviProvider->isPointReachable( from, center ) )
    return false;
  result = center;
  float height = 0.f;
  return m_ground.empty() || m_ground.getHeight( center.x, center.y, center.z, height );
}

bool CompanionNavigation::addAgent( size_t slot, const Position& start )
{
  auto& agent = m_agents[ slot ];
  dtCrowdAgentParams params{};
  params.height = 3.f;
  params.radius = companionRadius;
  params.maxAcceleration = 40.f;
  params.maxSpeed = agent.pace;
  params.collisionQueryRange = agent.pace * 0.5f;
  params.pathOptimizationRange = agent.pace * 3.f;
  params.updateFlags = DT_CROWD_ANTICIPATE_TURNS | DT_CROWD_OPTIMIZE_VIS | DT_CROWD_OPTIMIZE_TOPO |
                       DT_CROWD_OBSTACLE_AVOIDANCE | DT_CROWD_SEPARATION;
  params.separationWeight = 2.f;
  params.obstacleAvoidanceType = 3;
  const float point[]{ start.x, start.y, start.z };
  agent.id = m_pCrowd->addAgent( point, &params );
  if( agent.id < 0 )
    return false;
  if( Common::Util::distance( start, getPosition( agent.id ) ) > 0.5f )
  {
    remove( slot );
    return false;
  }
  return true;
}

bool CompanionNavigation::place( size_t slot, const Position& origin, const Position& point, Position& position )
{
  Position start{};
  if( !project( point, start ) || blocked( start, start ) || !hasClearPath( origin, start ) )
    return false;

  remove( slot );
  if( !addAgent( slot, start ) )
    return false;

  auto& agent = m_agents[ slot ];
  if( followGround( agent, getPosition( agent.id ), position ) )
    return true;

  remove( slot );
  return false;
}

CompanionNavigation::Position CompanionNavigation::placeAtStart( size_t slot, const Position& center, float radius )
{
  // Use stable slots even when the admitted lineup has gaps. A wide follow
  // formation can extend past the barrier before the party is released.
  const float angle = 6.2831853f * static_cast< float >( slot ) / m_agents.size();
  const float reach = std::min( 1.7f, radius * 0.75f );
  const Position offset{ std::sin( angle ) * reach, 0.f, std::cos( angle ) * reach };
  Position landing{};
  for( const auto& point : { center + offset, center + offset * 0.5f, center } )
  {
    // Both projection and crowd admission can move the requested point.
    if( place( slot, center, point, landing ) &&
        std::hypot( landing.x - center.x, landing.z - center.z ) <= radius )
      return landing;
  }
  remove( slot );
  return center;
}

bool CompanionNavigation::regroup( size_t slot, const Position& owner, Position& position )
{
  // Check visibility from the landing side. The old route may be on another floor.
  Position landing{};
  return chooseGoal( slot, owner, owner, owner, 0.f, landing ) && place( slot, owner, landing, position );
}

bool CompanionNavigation::walkTo( size_t slot, const Position& point, float speed, Position& destination )
{
  auto& agent = m_agents[ slot ];
  const auto ref = project( point, destination );
  if( agent.id < 0 || !ref || blocked( destination, destination ) )
    return false;

  auto* pAgent = m_pCrowd->getEditableAgent( agent.id );
  if( airborne( agent ) )
  {
    // Do not replace the off-mesh fall target; submit the new route on landing.
    pAgent->params.maxSpeed = speed;
    pAgent->params.maxAcceleration = speed * 2.f;
    agent.goal = destination;
    agent.moving = true;
    agent.stopPending = false;
    agent.replan = true;
    return true;
  }
  const float target[]{ destination.x, destination.y, destination.z };
  const auto start = pAgent->corridor.getFirstPoly();
  dtPolyRef path[ 96 ];
  int count = 0;
  if( dtStatusFailed( m_query.findPath( start, ref, pAgent->npos, target, &m_filter, path, &count, 96 ) ) ||
      !count || path[ count - 1 ] != ref )
    return false;

  pAgent->params.maxSpeed = speed;
  pAgent->params.maxAcceleration = speed * 2.f;
  agent.goal = destination;
  agent.moving = m_pCrowd->requestMoveTarget( agent.id, ref, target );
  if( agent.moving )
  {
    agent.stopPending = false;
    agent.replan = false;
  }
  return agent.moving;
}

bool CompanionNavigation::sample( size_t slot, Position& position )
{
  auto& agent = m_agents[ slot ];
  if( agent.id < 0 )
    return false;
  const auto* pAgent = m_pCrowd->getAgent( agent.id );
  if( !pAgent->active || pAgent->state == DT_CROWDAGENT_STATE_INVALID )
    return false;
  followGround( agent, getPosition( agent.id ), position );
  return true;
}

bool CompanionNavigation::step( size_t slot, uint64_t tickCount, const Position& owner, const Position& focus,
                                float targetDistance, Position& position, int spacing, float targetRadius, bool tanking,
                                Action::Facing facing, float rotation, bool mounted, uint32_t focusId )
{
  auto& agent = m_agents[ slot ];
  agent.spacing = spacing;
  if( agent.id < 0 )
  {
    Position start{};
    if( !chooseGoal( slot, owner, owner, owner, 0.f, start ) || !addAgent( slot, start ) )
      return false;
  }
  auto* pAgent = m_pCrowd->getEditableAgent( agent.id );
  if( !pAgent->active || pAgent->state == DT_CROWDAGENT_STATE_INVALID )
  {
    remove( slot );
    return false;
  }
  // Read the same corridor position as BNpc::moveTo. A second nearest-poly
  // search can select a different floor at a seam or underneath a bridge.
  const auto surface = getPosition( agent.id );
  const bool supported = followGround( agent, surface, position );
  if( airborne( agent ) )
  {
    // Detour publishes the gravity arc; defer range/stop/replan decisions until landing.
    agent.progressPoint = surface;
    agent.lastProgress = tickCount;
    return true;
  }
  tanking = tanking && Common::Util::distance( owner, focus ) > 1.f;
  const bool rangeChanged = agent.targetDistance != targetDistance || agent.targetRadius != targetRadius ||
                            agent.tanking != tanking || agent.facing != facing || agent.focusId != focusId;
  agent.focusId = focusId;
  agent.facing = facing;
  agent.rotation = rotation;
  agent.tanking = tanking;
  if( agent.evading )
  {
    agent.moveAt = 0;
    if( !agent.moving || Common::Util::distance( agent.goal, agent.escape ) > 0.1f )
    {
      Position floor{};
      const auto ref = project( agent.escape, floor );
      const float point[]{ floor.x, floor.y, floor.z };
      pAgent->params.maxSpeed = agent.pace = 7.5f;
      agent.goal = agent.escape;
      agent.moving = ref && m_pCrowd->requestMoveTarget( agent.id, ref, point );
      agent.evading = agent.moving;
    }
    return true;
  }
  agent.targetDistance = targetDistance;
  agent.targetRadius = targetRadius;
  if( rangeChanged )
    agent.moveAt = 0;
  else if( tickCount < agent.nextPlan )
    return true;
  // Stagger decisions and slow down on approach. Detour remains in charge of
  // acceleration and the path, including during catch-up.
  agent.nextPlan = tickCount + ( agent.moving ? 210 + ( slot * 73 ) % 170 : 200 );
  const float distance = Common::Util::distance( surface, focus ) - targetRadius;
  const bool combat = targetDistance > 0.f;
  const float tolerance = targetDistance > 4.f ? 1.25f : 0.4f;
  const float minimum = combat ? targetDistance - tolerance : 1.15f;
  float stop = 3.8f;
  if( combat )
    stop = targetDistance + tolerance;
  else if( spacing == 1 )
    stop = 2.8f;
  else if( spacing == 2 )
    stop = 5.9f;

  float pace = 2.8f;
  const float travel = combat ? std::abs( distance - targetDistance ) : distance;
  if( travel > 12.f )
    pace = 9.f;
  else if( travel > ( combat ? 3.f : stop + 2.f ) )
    pace = 6.7f + static_cast< float >( slot % 4 ) * 0.17f;
  else if( travel > ( combat ? tolerance : stop ) )
    pace = 4.8f;

  // Keep the slow approach near the rider to avoid overshooting formation.
  if( mounted && travel > stop + 2.f )
    pace *= 1.5f;

  if( pace != agent.pace )
  {
    pAgent->params.maxSpeed = pace;
    pAgent->params.collisionQueryRange = pace * 0.5f;
    pAgent->params.pathOptimizationRange = pace * 3.f;
    agent.pace = pace;
  }
  if( !agent.moving || Common::Util::distance( surface, agent.progressPoint ) > 0.45f )
  {
    agent.lastProgress = tickCount;
    agent.progressPoint = surface;
  }
  const bool stalled = tickCount - agent.lastProgress >= 1500;
  // Don't park in a doorway as soon as the leader comes into view. Finish
  // walking to the reserved spot so the agents behind can clear the turn.
  const bool facingAway = !tanking || ( surface.x - focus.x ) * ( owner.x - focus.x ) +
                                        ( surface.z - focus.z ) * ( owner.z - focus.z ) <
                                          -0.85f * ( distance + targetRadius ) * Common::Util::distance( owner, focus );
  const bool positioned = facing == Action::Facing::Any || Action::facingFrom( focus, rotation, surface ) == facing;
  const bool settled = facingAway && positioned && supported && distance >= minimum && distance < stop && !blocked( surface, surface ) &&
                       ( combat || surface.y - focus.y <= 0.6f || hasClearPath( surface, focus ) ) &&
                       ( !combat || Common::Util::distance( surface, owner ) <= 29.f ) &&
                       ( !agent.moving || Common::Util::distance( surface, agent.goal ) < 0.65f ) &&
                       hasLineOfSight( surface, focus, focusId );
  // Delay only the first step from rest. Keep following the current focus
  // during the wait, and never hold an escape or a tank positioning change.
  if( !agent.moving && !settled && !tanking && !blocked( surface, surface ) )
  {
    if( !agent.moveAt )
      agent.moveAt = m_departures.next( tickCount );
    if( tickCount < agent.moveAt )
    {
      agent.nextPlan = agent.moveAt;
      return true;
    }
  }
  agent.moveAt = 0;

  if( agent.moving && !rangeChanged && !settled && !stalled && Common::Util::distance( focus, agent.anchor ) <= 0.8f &&
      ( !tanking || Common::Util::distance( surface, agent.goal ) > 0.6f ) &&
      pAgent->targetState != DT_CROWDAGENT_TARGET_NONE && !blocked( agent.goal, agent.goal ) &&
      !unsafe( agent.goal, slot ) && hasLineOfSight( agent.goal, focus, focusId ) )
    return true;
  Position target{};
  if( settled || ( hasHazards() && !unsafe( surface, slot ) && unsafe( focus, slot ) && !combat ) ||
      !chooseGoal( slot, focus, surface, owner, targetDistance, target ) ||
      ( combat && Common::Util::distance( surface, target ) < 0.45f && hasLineOfSight( position, focus, focusId ) ) )
  {
    if( agent.moving )
      m_pCrowd->resetMoveTarget( agent.id );
    agent.moving = false;
  }
  else
  {
    if( stalled )
      agent.lastProgress = tickCount;
    Position floor{};
    const auto ref = project( target, floor );
    const float point[]{ floor.x, floor.y, floor.z };
    if( !ref || !m_pCrowd->requestMoveTarget( agent.id, ref, point ) )
    {
      this->stop( slot );
      return true;
    }
    agent.goal = target;
    agent.anchor = focus;
    agent.moving = true;
  }
  return true;
}
