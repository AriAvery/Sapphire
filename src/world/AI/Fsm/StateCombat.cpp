#include "StateCombat.h"
#include "Actor/BNpc.h"
#include "Actor/Player.h"
#include "Logging/Logger.h"
#include <Service.h>
#include <Util/UtilMath.h>

#include <Manager/TerritoryMgr.h>
#include <Manager/PlayerMgr.h>
#include <Territory/Territory.h>
#include <Navi/NaviProvider.h>

using namespace Sapphire::World;

void AI::Fsm::StateCombat::onUpdate( Entity::GameObjectPtr& pEntity, uint64_t tickCount )
{
  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( pEntity->getTerritoryId() );

  if( !pZone )
  {
    auto pos = pEntity->getPos();
    Logger::debug( "[StateCombat] onUpdate: Territory {} not found for BNpc {} Pos {} {} {}", pEntity->getTerritoryId(), pEntity->getId(),
                   pos.x, pos.y, pos.z);
    return;
  }
  auto pNaviProvider = pZone->getNaviProvider();

  if( auto pBNpc = pEntity->getAsBNpc() )
  {
    auto& bnpc = *pBNpc;
    const bool controlled = bnpc.hasStatusEffectByFlag( Common::StatusEffectFlag::LockControl );
    const bool rooted = controlled || bnpc.hasStatusEffectByFlag( Common::StatusEffectFlag::LockMovement );
    if( rooted && pNaviProvider && bnpc.getAgentId() != -1 && bnpc.getNaviIsPathing() )
    {
      pNaviProvider->resetMoveTarget( bnpc.getAgentId() );
      bnpc.setNaviIsPathing( false );
    }
    if( controlled )
      return;

    const bool hasQueuedAction = bnpc.hasAction() || bnpc.isFacingLocked();

    if( hasQueuedAction )
      return;

    auto pHatedActor = bnpc.hateListGetHighest();
    if( !pHatedActor )
      return;

    auto ignoreObstacles = bnpc.getController() && bnpc.getController()->getPath().m_flags & AI::Controller::Controller::PathFlags::IgnoreObstacles;

    if( !pHatedActor->isAlive() || bnpc.getTerritoryId() != pHatedActor->getTerritoryId() )
    {
      bnpc.deaggro( pHatedActor );
      m_routeTarget = 0;
      return;
    }

    auto distance = Common::Util::distance( bnpc.getPos(), pHatedActor->getPos() );

    // All possibilities to automatically lose aggro go here
    // todo: use status flags here instead of bnpc flags?
    if( !bnpc.hasFlag( Entity::NoDeaggro ) )
    {
      auto pInstance = pZone->getAsInstanceContent();
      // dungeon mobs dont spawn leash
      if( !pInstance )
      {
        if( bnpc.hasFlag( Entity::Immobile ) && distance > 40.0f )
        {
          bnpc.deaggro( pHatedActor );
          return;
        }
        else if( distance > 80.0f )
        {
          bnpc.deaggro( pHatedActor );
          return;
        }
      }
    }
    auto dtMove = tickCount - m_lastMoveTime;
    auto dtRot = tickCount - m_lastRotTime;
    if( dtRot == tickCount )
      dtRot = 300;

    float targetRadius = pHatedActor->getRadius();
    float stopDistance = targetRadius + bnpc.getNaviTargetReachedDistance() + bnpc.getCombatRange();
    float startDistance = stopDistance + 0.5f;

    // A tile rebuild or a spawn outside the mesh may leave no usable
    // corridor. Retry locally without suspending skills or melee attacks.
    if( pNaviProvider && !rooted && !bnpc.hasFlag( Entity::Immobile ) &&
        !pNaviProvider->isAgentNavigable( bnpc.getAgentId() ) && dtMove >= 1000 )
    {
      const auto id = pNaviProvider->updateAgentPosition( bnpc.getAgentId(), bnpc.getPos(), bnpc.getRadius(),
                                                         bnpc.getRunSpeed(), false, ignoreObstacles );
      bnpc.setAgentId( id );
      bnpc.setPathingActive( id != -1 );
      bnpc.setNaviIsPathing( false );
      m_lastMoveTime = tickCount;
    }
    const bool canNavigate = pNaviProvider && pNaviProvider->isAgentNavigable( bnpc.getAgentId() );
    // Without safe ground, fight in place like a stationary enemy. Keep
    // normal sight, range and leash rules instead of resetting every six seconds.
    if( !canNavigate && distance > 40.f && !bnpc.hasFlag( Entity::NoDeaggro ) && !pZone->getAsInstanceContent() )
    {
      bnpc.deaggro( pHatedActor );
      return;
    }
    const bool inReach = distance <= startDistance &&
      ( !pNaviProvider || pNaviProvider->visible( bnpc.getPos(), pHatedActor->getPos(), pHatedActor->getId() ) );
    // A tile rebuild, ledge or temporarily blocked approach must not reset a fight.
    if( rooted || inReach || m_routeTarget != pHatedActor->getId() )
    {
      m_routeTarget = pHatedActor->getId();
      m_unreachableSince = m_nextRouteCheck = 0;
    }
    if( !rooted && !inReach && canNavigate && !bnpc.hasFlag( Entity::Immobile ) &&
        !bnpc.hasFlag( Entity::NoDeaggro ) && !bnpc.getBoundEncounterId() &&
        ( tickCount >= m_nextRouteCheck || m_routeRevision != pNaviProvider->revision() ) )
    {
      m_nextRouteCheck = tickCount + 500;
      m_routeRevision = pNaviProvider->revision();
      if( pNaviProvider->isPointReachable( bnpc.getPos(), pHatedActor->getPos(), ignoreObstacles ) )
        m_unreachableSince = 0;
      else if( !m_unreachableSince )
        m_unreachableSince = tickCount;
      else if( tickCount - m_unreachableSince >= 6000 )
      {
        bnpc.deaggro( pHatedActor );
        m_routeTarget = 0;
        return;
      }
    }

    // Ranged casts must get a turn before we try to close to auto-attack range.
    if( m_skills.update( bnpc, *pHatedActor, *pZone, tickCount, distance ) )
      return;

    bool isPathing = bnpc.getNaviIsPathing();

    // movement
    if( canNavigate && !rooted && !bnpc.hasFlag( Entity::Immobile ) )
    {
      if( !inReach )
      {
        // Start chasing immediately. Only replan a live route when the target moves.
        if( !isPathing || ( dtMove >= 250 && Common::Util::distance( bnpc.getNaviMoveTarget(), pHatedActor->getPos() ) > 0.25f ) )
        {
          pNaviProvider->setMoveTarget( bnpc.getAgentId(), pHatedActor->getPos() );

          bnpc.moveTo( *pHatedActor );
          m_lastMoveTime = tickCount;
        }
      }
      else if( isPathing && distance <= stopDistance )
      {
        pNaviProvider->resetMoveTarget( bnpc.getAgentId() );
        bnpc.setNaviIsPathing( false );
      }
    }

    // ensure navi pos == bnpc pos
    if( pNaviProvider && pNaviProvider->isAgentNavigable( bnpc.getAgentId() ) )
    {
      auto pos = pNaviProvider->getAgentPos( bnpc.getAgentId() );
      auto myPos = bnpc.getPos();
      if( ( pos.x != myPos.x || pos.y != myPos.y || pos.z != myPos.z ) )
      {
        bnpc.setPos( pos );
      }
    }

    // rotation
    if( !bnpc.hasFlag( Entity::TurningDisabled ) && !hasQueuedAction )
    {
      if( dtRot >= 300 )
      {
        Common::Vector3 lookAtPos = pHatedActor->getPos();

        // If moving and outside combat range, face the movement direction (Navi Agent)
        if( isPathing && distance > stopDistance && pNaviProvider && pNaviProvider->isAgentNavigable( bnpc.getAgentId() ) )
        {
          auto naviPos = pNaviProvider->getAgentPos( bnpc.getAgentId() );
          float dx = naviPos.x - bnpc.getPos().x;
          float dz = naviPos.z - bnpc.getPos().z;
          // Only use heading if we actually moved enough to have a valid vector
          if( ( dx * dx + dz * dz ) > 0.0001f )
          {
            lookAtPos = naviPos;
          }
        }

        bnpc.face( lookAtPos );
        bnpc.sendPositionUpdate( tickCount );
        m_lastRotTime = tickCount;
      }
    }

    // combat
    if( inReach && !bnpc.hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) )
    {
      bnpc.processGambits( tickCount );
      if( bnpc.hasAction() || bnpc.isFacingLocked() )
        return;

      // in combat range. ATTACK!
      if( !bnpc.hasFlag( Entity::BNpcFlag::AutoAttackDisabled ) && bnpc.isFacingTarget( *pHatedActor, 0.99f ) )
      {
        bnpc.autoAttack( pHatedActor );
      }
    }
  }
  m_lastTick = tickCount;
}

void AI::Fsm::StateCombat::onEnter( Entity::GameObjectPtr& pEntity )
{
  m_routeTarget = 0;
  auto npc = pEntity->getAsBNpc();
  if( !npc || !npc->isAlive() )
    return;
  m_skills.begin( npc->getTerritoryTypeId(), npc->getBNpcNameId(), npc->getBNpcBaseId(),
                  npc->getLayoutId(), npc->getLevel() );
  npc->setState( Entity::BNpcState::Combat );
  npc->setNaviIsPathing( false );
  // Updating the agent parameters resubmits its route. Set the run speed once.
  auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( npc->getTerritoryId() );
  if( zone && zone->getNaviProvider() && npc->getAgentId() != -1 )
    zone->getNaviProvider()->updateAgentParameters( npc->getAgentId(), npc->getRadius(), true, npc->getRunSpeed() );
}

void AI::Fsm::StateCombat::onExit( Entity::GameObjectPtr& pEntity )
{
  if( auto pBNpc = pEntity->getAsBNpc() )
  {
    auto& bnpc = *pBNpc;

    m_skills.disengage();
    bnpc.hateListClear();
    bnpc.changeTarget( Common::INVALID_GAME_OBJECT_ID64 );
    bnpc.setStance( Common::Stance::Passive );
    bnpc.setOwner( nullptr );
  }
}
