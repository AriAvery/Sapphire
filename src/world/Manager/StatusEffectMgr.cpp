#include "StatusEffectMgr.h"

#include "Actor/Chara.h"
#include "Actor/BNpc.h"
#include "Actor/CombatDamage.h"
#include "Actor/Player.h"
#include "StatusEffect/StatusEffect.h"

#include "Network/Util/PacketUtil.h"
#include <Network/CommonActorControl.h>

#include <Math/CalcStats.h>
#include <Util/Util.h>

using namespace Sapphire;
using namespace Sapphire::World::Manager;


void StatusEffectMgr::applyTick( Entity::CharaPtr pSource, Entity::CharaPtr pTarget, Common::ParamModifier type, uint32_t potency )
{
  if( !pSource || !pTarget || !pTarget->isAlive() || pSource->getTerritoryId() != pTarget->getTerritoryId() ||
      !pSource->canResolveAction( *pTarget ) )
    return;

  if( type == Common::ParamModifier::Refresh )
  {
    if( pTarget->hasStatusEffect( 751 ) ) return;
    restoreMP( pTarget, Math::CalcStats::calcMpRefresh( potency, pTarget->getEffectiveLevel() ) );
    return;
  }
  if( auto pPlayer = pSource->getAsPlayer(); pPlayer && !pPlayer->getEquippedWeapon() )
    return;

  const auto role = pSource->getRole();
  const bool magical = role == Common::Role::RangedMagical || role == Common::Role::Healer;
  const auto weapon = magical ? pSource->getMagicalWeaponDamage() : pSource->getPhysicalWeaponDamage();
  const auto speed = pSource->isPlayer() ? Math::CalcStats::speed( *pSource ) / 1000.f : 1.f;
  if( type == Common::ParamModifier::TickDamage )
  {
    auto stat = magical ? Common::BaseParam::Intelligence : Common::BaseParam::Strength;
    if( !magical && pSource->getPrimaryStat() == Common::BaseParam::Dexterity )
      stat = Common::BaseParam::Dexterity;

    const auto result = Math::CalcStats::calcActionDamage( *pSource, potency, stat, weapon );
    auto amount = result.first * speed;
    if( !magical ) amount *= pSource->getModifier( Common::ParamModifier::PhysicalDamagePercent );
    if( pTarget->isBattleNpc() && pTarget->hasStatusEffect( 638 ) ) amount *= 1.1f;
    if( magical )
      if( auto foe = pTarget->getStatusEffectById( 140 ) )
        amount *= 1.f + foe->getParam() / 100.f;
    damage( pSource, pTarget, static_cast< uint32_t >( amount ) );
  }
  else if( type == Common::ParamModifier::TickHeal )
  {
    const auto result = Math::CalcStats::calcActionHealing( *pSource, potency, weapon );
    float seal = pSource->hasStatusEffect( 159 ) ? 1.3f : 1.f;
    if( pSource->hasStatusEffect( 317 ) ) seal *= 1.2f;
    if( pSource->hasStatusEffect( 791 ) ) seal *= 1.2f;
    const auto received = pTarget->getModifier( Common::ParamModifier::HealingMagicRecoveryPercent );
    heal( pSource, pTarget, static_cast< uint32_t >( result.first * speed * seal * std::max( 0.f, received ) ) );
  }
}

void StatusEffectMgr::damage( Entity::CharaPtr pSource, Entity::CharaPtr pTarget, uint32_t amount )
{
  // Periodic damage bypasses ActionResultBuilder. Match Livia's armor
  // and Ultima's opening ward without changing unrelated status effects.
  if( pTarget->isBattleNpc() )
  {
    const auto layout = pTarget->getAsBNpc()->getLayoutId();
    if( ( pTarget->getTerritoryTypeId() == 217 && layout == 4249676 ) ||
        ( pTarget->getTerritoryTypeId() == 224 && layout == 4305689 && pTarget->hasStatusEffect( 350 ) ) )
      amount /= 100;
  }
  int32_t aggro = Sapphire::Math::CalcStats::calcAggro( *pSource, amount, 1.0f );
  Entity::applyCombatDamage( *pTarget, pSource, amount, aggro, true, true );
}

void StatusEffectMgr::heal( Entity::CharaPtr pSource, Entity::CharaPtr pTarget, uint32_t amount )
{
  pTarget->heal( amount );

  const auto aggro = Math::CalcStats::calcAggro( *pSource, amount, 0.5f );
  Entity::applyHealingEnmity( pSource, pTarget, aggro );
}

void StatusEffectMgr::restoreMP( Entity::CharaPtr pTarget, uint32_t amount )
{
  pTarget->restoreMP( amount );
}

void StatusEffectMgr::applyStatusEffect( Entity::CharaPtr pSource, Entity::CharaPtr pTarget, uint32_t id, int32_t duration, uint8_t param,
                        const std::vector< World::Action::StatusModifier >& modifiers, uint32_t flag, bool shouldOverride )
{
  auto pStatus = Sapphire::StatusEffect::make_StatusEffect( id, pSource, pTarget, duration, modifiers, flag, 3000 );
  pStatus->setParam( param );

  applyStatusEffect( pTarget, pStatus, shouldOverride );
}

void StatusEffectMgr::applyStatusEffectSelf( Entity::CharaPtr pSource, uint32_t id, int32_t duration, uint8_t param,
                            const std::vector< World::Action::StatusModifier >& modifiers, uint32_t flag, bool shouldOverride )
{
  auto pStatus = Sapphire::StatusEffect::make_StatusEffect( id, pSource, pSource, duration, modifiers, flag, 3000 );
  pStatus->setParam( param );

  applyStatusEffect( pSource, pStatus, shouldOverride );
}

void StatusEffectMgr::replaceStatusEffect( Entity::CharaPtr pSource, Entity::CharaPtr pTarget, Sapphire::StatusEffect::StatusEffectPtr& pOldStatus, uint32_t id,
                          int32_t duration, uint8_t param, const std::vector< World::Action::StatusModifier >& modifiers, uint32_t flag )
{
  auto pStatus = Sapphire::StatusEffect::make_StatusEffect( id, pSource, pTarget, duration, modifiers, flag, 3000 );
  pStatus->setParam( param );

  replaceStatusEffect( pTarget, pOldStatus, pStatus );
}

void StatusEffectMgr::replaceStatusEffectSelf( Entity::CharaPtr pSource, Sapphire::StatusEffect::StatusEffectPtr& pOldStatus, uint32_t id,
                              int32_t duration, uint8_t param, const std::vector< World::Action::StatusModifier >& modifiers, uint32_t flag )
{
  auto pStatus = Sapphire::StatusEffect::make_StatusEffect( id, pSource, pSource, duration, modifiers, flag, 3000 );
  pStatus->setParam( param );

  replaceStatusEffect( pSource, pOldStatus, pStatus );
}

void StatusEffectMgr::applyStatusEffect( Entity::CharaPtr pTarget, Sapphire::StatusEffect::StatusEffectPtr& pStatus, bool shouldOverride )
{
  uint32_t statusId = pStatus->getId();
  Entity::CharaPtr pSource = pStatus->getSrcActor();

  if( shouldOverride )
  {
    for( auto const& entry : pTarget->getStatusEffectMap() )
    {
      auto statusEffect = entry.second;
      if( statusEffect->getId() == statusId && statusEffect->getSrcActorId() == pStatus->getSrcActorId() )
      {
        statusEffect->refresh( pStatus->getDuration() );
        pStatus->setSlot( statusEffect->getSlot() );

        Network::Util::Packet::sendHudParam( *pTarget );

        auto aggro = Sapphire::Math::CalcStats::calcStatusAggro( *pSource );
        if( pStatus->getFlag() & static_cast< uint8_t >( Common::StatusEffectFlag::BuffCategory ) )
        {
          splitAggroApplication( pSource, pTarget, aggro );
        }
        else if( pStatus->getFlag() & static_cast< uint8_t >( Common::StatusEffectFlag::DebuffCategory ) )
        {
          pTarget->onActionHostile( pSource, aggro );
        }
        return;
      }
    }
  }

  if( !shouldOverride )
    pTarget->addStatusEffectByIdIfNotExist( pStatus );
  else
    pTarget->addStatusEffectById( pStatus );

  Network::Util::Packet::sendHudParam( *pTarget );

  auto aggro = Sapphire::Math::CalcStats::calcStatusAggro( *pSource );
  if( pStatus->getFlag() & static_cast< uint8_t >( Common::StatusEffectFlag::BuffCategory ) )
  {
    splitAggroApplication( pSource, pTarget, aggro );
  }
  else if( pStatus->getFlag() & static_cast< uint8_t >( Common::StatusEffectFlag::DebuffCategory ) )
  {
    pTarget->onActionHostile( pSource, aggro );
  }
}

void StatusEffectMgr::replaceStatusEffect( Entity::CharaPtr pTarget, Sapphire::StatusEffect::StatusEffectPtr& pOldStatus, Sapphire::StatusEffect::StatusEffectPtr& pNewStatus )
{
  Entity::CharaPtr pSource = pNewStatus->getSrcActor();
  pTarget->replaceSingleStatusEffect( pOldStatus->getSlot(), pNewStatus );

  auto aggro = Sapphire::Math::CalcStats::calcStatusAggro( *pSource );
  if( pNewStatus->getFlag() & static_cast< uint8_t >( Common::StatusEffectFlag::BuffCategory ) )
  {
    splitAggroApplication( pSource, pTarget, aggro );
  }
  else if( pNewStatus->getFlag() & static_cast< uint8_t >( Common::StatusEffectFlag::DebuffCategory ) )
  {
    pTarget->onActionHostile( pSource, aggro );
  }
}

void StatusEffectMgr::splitAggroApplication( Entity::CharaPtr pSource, Entity::CharaPtr pTarget, float aggro )
{
  auto hateList = pTarget->getHateList();

  if( !hateList.empty() )
    aggro = aggro / hateList.size();

  for( auto entry : hateList )
  {
    if( entry && entry->isAlive() )
    {
      entry->onActionHostile( pSource, aggro );
    }
  }
}
