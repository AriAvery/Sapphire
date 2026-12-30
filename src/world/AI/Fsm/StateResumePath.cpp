#include "StateResumePath.h"
#include "Actor/BNpc.h"
#include "Logging/Logger.h"
#include <Service.h>
#include <Manager/TerritoryMgr.h>

#include <Territory/Territory.h>
#include <Navi/NaviProvider.h>

#include <AI/Controller/Controller.h>
#include <AI/Controller/BNpcOverworldController.h>

using namespace Sapphire::World;

void AI::Fsm::StateResumePath::onUpdate( Entity::GameObjectPtr& pEntity, uint64_t tickCount )
{
  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( pEntity->getTerritoryId() );
  auto pNaviProvider = pZone ? pZone->getNaviProvider() : nullptr;

  if( auto pBNpc = pEntity->getAsBNpc() )
  {
    auto& bnpc = *pBNpc;

    if( bnpc.hasFlag( Entity::NoRoam ) || bnpc.hasFlag( Entity::Immobile ) )
    {
      bnpc.setRoamTargetReached( true );
      return;
    }

    const auto agentId = bnpc.getAgentId();
    if( pNaviProvider && agentId != -1 &&
        !pNaviProvider->hasTargetState( agentId ) )
      pNaviProvider->setMoveTarget( agentId, bnpc.getRoamTargetPos() );

    if( bnpc.moveTo( bnpc.getRoamTargetPos() ) ||
        m_returnProgress.recover( bnpc, pNaviProvider.get(), bnpc.getRoamTargetPos(), tickCount ) )
    {
      bnpc.setRoamTargetReached( true );
      bnpc.setLastRoamTargetReachedTime( Common::Util::getTimeSeconds() );
    }
  }
}

void AI::Fsm::StateResumePath::onEnter( Entity::GameObjectPtr& pEntity )
{
  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( pEntity->getTerritoryId() );
  auto pNaviProvider = pZone ? pZone->getNaviProvider() : nullptr;

  if( auto pBNpc = pEntity->getAsBNpc() )
  {
    auto& bnpc = *pBNpc;

    m_returnProgress.begin( bnpc );
    bnpc.setRoamTargetReached( false );

    auto pController = pBNpc->getController();
    auto& path = pController->getPath();

    // Rejoin the interrupted leg even if the chase ended near a later point.
    if( path.m_points.size() > path.m_currPointIndex )
      bnpc.setRoamTargetPos( path.m_points[ path.m_currPointIndex ] );
    else
      bnpc.setRoamTargetPos( bnpc.getSpawnPos() );

    const auto agentId = bnpc.getAgentId();
    if( pNaviProvider && agentId != -1 )
      pNaviProvider->setMoveTarget( agentId, bnpc.getRoamTargetPos() );
  }
}

void AI::Fsm::StateResumePath::onExit( Entity::GameObjectPtr& pEntity )
{
  if( auto pBNpc = pEntity->getAsBNpc() )
  {
    auto& bnpc = *pBNpc;

    bnpc.setOwner( nullptr );
    bnpc.setRoamTargetReached( false );
    m_returnProgress.finish( bnpc );
  }
}
