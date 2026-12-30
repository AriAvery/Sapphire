#include "StateRetreat.h"
#include "Actor/BNpc.h"
#include "Logging/Logger.h"
#include <Service.h>
#include <Manager/TerritoryMgr.h>

#include <Territory/Territory.h>
#include <Navi/NaviProvider.h>

using namespace Sapphire::World;

void AI::Fsm::StateRetreat::onUpdate( Entity::GameObjectPtr& pEntity, uint64_t tickCount )
{
  auto elapsedHeal = tickCount - m_lastHeal;

  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( pEntity->getTerritoryId() );
  auto pNaviProvider = pZone ? pZone->getNaviProvider() : nullptr;

  if( auto pBNpc = pEntity->getAsBNpc() )
  {
    auto& bnpc = *pBNpc;

    if( bnpc.hasFlag( Entity::Immobile ) || bnpc.moveTo( bnpc.getSpawnPos() ) ||
        m_returnProgress.recover( bnpc, pNaviProvider.get(), bnpc.getSpawnPos(), tickCount ) )
    {
      bnpc.setRoamTargetReached( true );
      bnpc.setLastRoamTargetReachedTime( Common::Util::getTimeSeconds() );
    }

    if( elapsedHeal >= 2500 && bnpc.getHpPercent() < 100 )
    {
      bnpc.heal( bnpc.getMaxHp() / 10.f );
      m_lastHeal = tickCount;
    }
  }
}

void AI::Fsm::StateRetreat::onEnter( Entity::GameObjectPtr& pEntity )
{
  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( pEntity->getTerritoryId() );
  auto pNaviProvider = pZone ? pZone->getNaviProvider() : nullptr;

  if( auto pBNpc = pEntity->getAsBNpc() )
  {
    auto& bnpc = *pBNpc;

    bnpc.setRoamTargetReached( false );
    m_returnProgress.begin( bnpc );

    bnpc.setState( Entity::BNpcState::Retreat );

    if( pNaviProvider )
    {
      auto& path = bnpc.getController()->getPath();
      path.m_type = Controller::Controller::PathType::FixedPos;
      path.m_targetPos = bnpc.getSpawnPos();
      path.m_flags = static_cast< Controller::Controller::PathFlags >( Controller::Controller::PathFlags::IgnoreActorCollision | Controller::Controller::PathFlags::IgnoreObstacles );
      path.m_targetReachedDist = 0.5f;

      pNaviProvider->updateAgentParameters( bnpc.getAgentId(), bnpc.getRadius(), true, bnpc.getRunSpeed(), true, true );
      pNaviProvider->setMoveTarget( bnpc.getAgentId(), path.m_targetPos );

      bnpc.moveTo( path.m_targetPos );
    }
  }
}

void AI::Fsm::StateRetreat::onExit( Entity::GameObjectPtr& pEntity )
{
  if( auto pBNpc = pEntity->getAsBNpc() )
  {
    auto& bnpc = *pBNpc;

    bnpc.setOwner( nullptr );
    bnpc.setRoamTargetReached( false );
    m_returnProgress.finish( bnpc );
    bnpc.setRot( bnpc.getSpawnRot() );

    bnpc.setState( Entity::BNpcState::Idle );

    auto& path = bnpc.getController()->getPath();
    path.reset();
    auto zone = Common::Service< World::Manager::TerritoryMgr >::ref().getTerritoryByGuId( bnpc.getTerritoryId() );
    if( zone && zone->getNaviProvider() )
      zone->getNaviProvider()->updateAgentParameters( bnpc.getAgentId(), bnpc.getRadius(), true, bnpc.getRunSpeed() );

    if( bnpc.getHpPercent() < 100 )
      bnpc.heal( bnpc.getMaxHp() );
  }
}

