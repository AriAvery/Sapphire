#include "StateFollowPath.h"
#include "Actor/GameObject.h"
#include "Actor/BNpc.h"
#include "Logging/Logger.h"
#include <Service.h>
#include <Manager/TerritoryMgr.h>

#include <Territory/Territory.h>
#include <Navi/NaviProvider.h>

#include <AI/Controller/Controller.h>
#include <AI/Controller/BNpcOverworldController.h>

using namespace Sapphire::World;

void AI::Fsm::StateFollowPath::onUpdate( Entity::GameObjectPtr& pEntity, uint64_t tickCount )
{
  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( pEntity->getTerritoryId() );
  if( !pZone )
    return;

  auto pNaviProvider = pZone->getNaviProvider();

  if( auto pController = pEntity->getController() )
  {
    // todo: support pathing for non bnpc?
    auto pBNpc = pEntity->getAsBNpc();

    if( !pBNpc )
      return;

    auto& path = pController->getPath();
    if( !path.m_active )
      return;

    // we don't wanna account for radius in this path request but leave some leeway in case pos is slightly off
    if( path.m_flags & AI::Controller::Controller::PathFlags::PathToExactPos )
      path.m_targetReachedDist = 0.5f;

    const auto now = tickCount;
    const auto elapsed = now > m_lastTick ? now - m_lastTick : 0;
    const bool ignoreNavmesh = path.m_flags & AI::Controller::Controller::PathFlags::IgnoreNavmesh;

    // Navi target updates do not need to be requested every actor tick. Direct
    // paths do, because the controller itself advances the actor position.
    if( !ignoreNavmesh && elapsed < 250 )
      return;

    if( pBNpc->hasFlag( Entity::NoRoam ) || pBNpc->hasFlag( Entity::Immobile ) || !pBNpc->pathingActive() )
    {
      pBNpc->setRoamTargetReached( true );
      return;
    }

    if( !ignoreNavmesh && ( !pNaviProvider || pBNpc->getAgentId() == -1 ) )
      return;

    const auto moveDirectly = [ & ]( const Common::Vector3& destination )
    {
      const auto currentPos = pBNpc->getPos();
      const auto delta = destination - currentPos;
      const auto distance = delta.length();
      // A new path has no prior tick. Using server uptime as its first
      // movement interval would teleport the escort straight to the exit.
      const auto step = m_lastTick ? pBNpc->getCurrentSpeed() * static_cast< float >( elapsed ) / 1000.f : 0.f;

      pBNpc->face( destination );
      if( distance <= pBNpc->getNaviTargetReachedDistance() || step >= distance )
      {
        pBNpc->setPos( destination );
        return true;
      }

      if( step > 0.f )
        pBNpc->setPos( currentPos + delta.normalize() * step );
      return false;
    };

    Common::Vector3 targetPos = pBNpc->getPos();

    // path to target
    if( path.m_type == AI::Controller::Controller::PathType::TargetId )
    {
      auto pEntity = pZone->getEntityById( path.m_targetId );
      if( pEntity )
      {
        targetPos = pEntity->getPos();
        path.m_targetPos = targetPos;
      }
    }

    if( path.m_type == AI::Controller::Controller::PathType::FixedPos )
      targetPos = path.m_targetPos;

    bool reachedTarget = false;
    if( path.m_type == AI::Controller::Controller::PathType::TargetId || path.m_type == AI::Controller::Controller::PathType::FixedPos )
    {
      reachedTarget = ignoreNavmesh ? moveDirectly( targetPos ) : pBNpc->moveTo( targetPos, path.m_targetReachedDist );
      if( reachedTarget )
      {
        path.m_active = false;
        if( m_onDestReachCb )
          m_onDestReachCb();
      }
    }
    // follow predefined path
    else if( path.m_type == AI::Controller::Controller::PathType::PointList || path.m_type == AI::Controller::Controller::PathType::ServerPath )
    {
      if( path.m_currPointIndex >= path.m_points.size() )
      {
        path.m_active = false;
        return;
      }

      const auto index = path.m_currPointIndex;
      targetPos = path.m_points[ index ];
      reachedTarget = ignoreNavmesh ? moveDirectly( targetPos ) : pBNpc->moveTo( targetPos, path.m_targetReachedDist );
      if( reachedTarget )
      {
        const bool notify = path.m_prevPointIndex != index;
        const bool more = path.advancePoint();
        if( notify && m_onPointReachCb )
        {
          m_onPointReachCb( targetPos );
          if( pController->getCurrentState().get() != this )
            return;
        }
        if( !more )
        {
          m_lastTick = now;
          if( m_onDestReachCb )
            m_onDestReachCb();
          return;
        }
        targetPos = path.m_targetPos;
        pBNpc->face( targetPos );
      }
    }

    if( !ignoreNavmesh && !reachedTarget )
      pNaviProvider->setMoveTarget( pBNpc->getAgentId(), targetPos );

    pBNpc->setRoamTargetPos( targetPos );
    m_lastTick = now;
  }

}

void AI::Fsm::StateFollowPath::onEnter( Entity::GameObjectPtr& pEntity )
{
  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( pEntity->getTerritoryId() );
  if( !pZone )
    return;

  auto pNaviProvider = pZone->getNaviProvider();

  auto pController = pEntity->getController();
  if( !pController )
    return;

  if( auto pBNpc = pEntity->getAsBNpc() )
  {
    auto& bnpc = *pBNpc;

    auto& path = pController->getPath();

    if( path.m_targetReachedDist == std::numeric_limits< float >::max() )
      path.m_targetReachedDist = bnpc.getNaviTargetReachedDistance();

    bnpc.setNaviIsPathing( true );
    bnpc.setPathingActive( true );
    bnpc.setRoamTargetPos( path.m_targetPos );

    using PathController = Controller::Controller;
    if( !pNaviProvider && path.m_type == PathController::PathType::ServerPath )
      path.m_flags = static_cast< PathController::PathFlags >( path.m_flags | PathController::IgnoreNavmesh );
    const bool ignoreNavmesh = path.m_flags & PathController::IgnoreNavmesh;

    if( !ignoreNavmesh && pNaviProvider && bnpc.getAgentId() == -1 )
    {
      bnpc.setAgentId( pNaviProvider->addAgent( bnpc.getPos(), bnpc.getRadius(), bnpc.getCurrentSpeed() ) );
    }

    if( ( !ignoreNavmesh && !pNaviProvider ) || bnpc.hasFlag( Entity::NoRoam ) || bnpc.hasFlag( Entity::Immobile ) )
    {
      bnpc.setRoamTargetReached( true );
      return;
    }

    // disable agent-agent collision, restore in onExit
    bool ignoreActorCollision = path.m_flags & Controller::Controller::PathFlags::IgnoreActorCollision;
    bool ignoreObstacles = path.m_flags & Controller::Controller::PathFlags::IgnoreObstacles;

    if( pNaviProvider && bnpc.getAgentId() != -1 )
    {
      pNaviProvider->updateAgentParameters( pBNpc->getAgentId(), pBNpc->getRadius(), false, pBNpc->getCurrentSpeed(), ignoreActorCollision, ignoreObstacles );
    }

    path.m_restoreDefaultPathOnExit = ( path.m_flags & Controller::Controller::PathFlags::RestoreDefaultPathOnExit );

    // The controller resolved the points when it accepted the command.
    // Re-entering after combat must keep the next waypoint and direction.
    m_lastTick = 0;
  }
}

void AI::Fsm::StateFollowPath::onExit( Entity::GameObjectPtr& pEntity )
{
  if( auto pBNpc = pEntity->getAsBNpc() )
  {
    pBNpc->setRoamTargetReached( false );
    pBNpc->setNaviIsPathing( false );

    if( auto pController = pBNpc->getController() )
    {
      auto& path = pController->getPath();

      auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
      auto pZone = teriMgr.getTerritoryByGuId( pBNpc->getTerritoryId() );
      if( !pZone )
        return;

      auto pNaviProvider = pZone->getNaviProvider();

      // allow agent-agent collision again if it was unset for this request
      if( pNaviProvider && pBNpc->getAgentId() != -1 )
        pNaviProvider->updateAgentParameters( pBNpc->getAgentId(), pBNpc->getRadius(), false, pBNpc->getCurrentSpeed(), false, false );

      // restore default server path if specified
      if( path.m_restoreDefaultPathOnExit && path.m_defaultServerPathId )
      {
        path.reset();

        path.m_points = pZone->getServerPathPoints( path.m_defaultServerPathId );
        if( path.m_points.empty() )
          return;
        path.m_active = true;
        path.m_type = path.m_defaultType;
        path.m_serverPathId = path.m_defaultServerPathId;
        path.m_flags = path.m_defaultFlags;
        path.m_currPointIndex = path.nearestPoint( pBNpc->getPos() );
        path.m_targetPos = path.m_points[ path.m_currPointIndex ];
      }
    }
  }
}

void AI::Fsm::StateFollowPath::setOnPointReachedCb( const std::function< void( Common::Vector3 ) >& onPointReachCb )
{
  m_onPointReachCb = onPointReachCb;
}

void AI::Fsm::StateFollowPath::setOnDestReachedCb( const std::function< void() >& onDestReachCb )
{
  m_onDestReachCb = onDestReachCb;
}
