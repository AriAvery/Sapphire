#pragma once

#include "Actor/BNpc.h"
#include "Actor/Chara.h"
#include <Manager/TerritoryMgr.h>
#include <Navi/NaviProvider.h>
#include <Service.h>
#include <Territory/Territory.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Sapphire::World::Encounter
{
  inline void moveQuestNpc( Entity::BNpc& actor, Entity::Chara& opponent, uint32_t actionId )
  {
    if( actionId != 1291 && actionId != 2262 && actionId != 4743 )
      return;
    if( !actor.isAlive() || !opponent.isAlive() || actor.getTerritoryId() != opponent.getTerritoryId() ||
        actor.hasFlag( Entity::Immobile ) ||
        actor.hasStatusEffectByFlag( Common::StatusEffectFlag::LockMovement ) ||
        actor.hasStatusEffectByFlag( Common::StatusEffectFlag::LockControl ) )
      return;

    const auto start = actor.getPos();
    const auto target = opponent.getPos();
    const float dx = target.x - start.x;
    const float dz = target.z - start.z;
    const float distance = std::hypot( dx, dz );
    if( !std::isfinite( distance ) || distance < 0.01f || !std::isfinite( start.y ) )
      return;

    // Backstep retreats 15 yalms. Shukuchi and Quickstep stop at melee range.
    const float travel = actionId == 1291 ? -15.f : std::min( actionId == 2262 ? 20.f : 40.f, distance - 2.f );
    if( actionId != 1291 && travel <= 0.f )
      return;
    const Common::Vector3 destination{ start.x + dx / distance * travel, start.y, start.z + dz / distance * travel };

    auto& territories = Common::Service< Manager::TerritoryMgr >::ref();
    auto zone = territories.getTerritoryByGuId( actor.getTerritoryId() );
    if( !zone )
      return;
    auto nav = zone->getNaviProvider();
    const auto oldId = actor.getAgentId();
    if( !nav || !nav->hasNaviMesh() || oldId < 0 || !nav->isAgentNavigable( oldId ) ||
        !nav->isPointReachable( start, destination ) || !nav->hasLineOfSight( start, destination ) )
      return;

    // Reserve a valid landing before releasing the old agent. A failed dash
    // must leave the NPC able to pursue its opponent.
    const auto newId = nav->addAgent( destination, actor.getRadius(), actor.getCurrentSpeed() );
    if( newId < 0 )
      return;
    nav->removeAgent( oldId );
    actor.setAgentId( newId );
    actor.setNaviIsPathing( false );
    actor.warpTo( nav->getAgentPos( newId ) );
    zone->updateActorPosition( actor );
  }
}
