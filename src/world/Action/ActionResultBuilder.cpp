#include "ActionResultBuilder.h"
#include "Job/Traits.h"
#include <cmath>
#include <algorithm>
#include <Random/RNGMgr.h>
#include "ActionResult.h"

#include <Actor/Player.h>
#include <StatusEffect/StatusEffect.h>
#include <Inventory/Item.h>
#include <Actor/BNpc.h>
#include <Math/CalcStats.h>

#include <Network/PacketWrappers/EffectPacket.h>
#include <Network/PacketWrappers/EffectPacket1.h>

#include <Territory/Territory.h>
#include <Territory/InstanceContent.h>
#include <xiv_offline/OfflineMode.h>
#include <xiv_offline/PalaceItems.h>

#include <Util/Util.h>
#include <Util/UtilMath.h>
#include <Exd/ExdData.h>

#include <Logging/Logger.h>
#include <Manager/TerritoryMgr.h>
#include <Manager/MgrUtil.h>
#include <Service.h>

#include <Manager/TaskMgr.h>
#include <Task/ActionIntegrityTask.h>
#include "NpcTiming.h"

using namespace Sapphire;
using namespace Sapphire::World::Action;
using namespace Sapphire::World::Manager;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

ActionResultBuilder::ActionResultBuilder( Entity::CharaPtr source, uint32_t actionId, float aggroModifier, uint32_t resultId, uint32_t requestId ) :
  m_sourceChara( std::move( source ) ),
  m_actionId( actionId ),
  m_aggroModifier( aggroModifier ),
  m_resultId( resultId ),
  m_requestId( requestId )
{

}

namespace
{
  uint32_t palaceAmount( Entity::Chara& source, Entity::Chara& target, uint32_t amount, bool healing )
  {
    if( source.getTerritoryTypeId() != 561 || !Common::isOfflineSession() ||
        source.getTerritoryId() != target.getTerritoryId() )
      return amount;

    auto zone = Common::Service< World::Manager::TerritoryMgr >::ref()
                  .getTerritoryByGuId( source.getTerritoryId() );
    if( !zone )
      return amount;

    auto floor = zone->getAsInstanceContent();
    if( !floor || floor->getInstanceContentId() != 60001 || floor->getState() != DutyInProgress ||
        !floor->isPlayerBound( source.isPlayer() ? source.getId() : target.getId() ) )
      return amount;

    const auto time = Common::Util::getTimeMs();
    if( healing )
    {
      if( source.isPlayer() && &source == &target )
        return World::Palace::healing( *floor, amount, time );
      return amount;
    }

    auto enemy = [&]( uint32_t id ) { return World::Palace::isPalaceEnemy( *floor, id ); };
    if( source.isPlayer() && target.isBattleNpc() && enemy( target.getId() ) )
      return World::Palace::outgoing( *floor, amount, time );
    if( source.isBattleNpc() && enemy( source.getId() ) && target.isPlayer() )
      return World::Palace::incoming( *floor, amount, time );
    return amount;
  }

  // In 3.3 a direct heal is a target effect even when the recipient is
  // the caster. A drain on an attack is explicitly flagged EffectOnSource.
  bool isDirectHpRecovery( uint8_t type, uint8_t flags )
  {
    return ( type == Common::TypeRecoverHp || type == Common::TypeCriticalRecoverHp ) &&
           !( flags & static_cast< uint8_t >( Common::ActionResultFlag::EffectOnSource ) );
  }
}

void ActionResultBuilder::addResultToActor( Entity::CharaPtr& chara, ActionResultPtr result )
{
  auto it = m_actorResultsMap.find( chara );
  if( it == m_actorResultsMap.end() )
  {
    m_actorResultsMap[ chara ].push_back( std::move( result ) );
    return;
  }

  it->second.push_back( std::move( result ) );
}

void ActionResultBuilder::heal( Entity::CharaPtr& effectTarget, Entity::CharaPtr& healingTarget, uint32_t amount, Common::CalcResultType hitType, Common::ActionResultFlag flag )
{
  float aggro = m_aggroModifier;
  if( !m_applyHealAggro )
    aggro = 0;

  m_applyStatusAggro = false; // Status effects only apply aggro if there is no damage or heal from the action itself
  ActionResultPtr nextResult = make_ActionResult( m_sourceChara, healingTarget );
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto actionData = exdData.getRow< Excel::Action >( m_actionId );
  if( static_cast< Common::ActionCategory >( actionData->data().Category ) == Common::ActionCategory::Spell )
  {
    const auto recovery = healingTarget->getModifier( Common::ParamModifier::HealingMagicRecoveryPercent );
    nextResult->setHealingSpell( m_actionId, m_sourceChara->hasStatusEffect( 792 ) );
    if( m_sourceChara->hasStatusEffect( 840 ) ) amount = amount * 105 / 100;
    if( m_sourceChara->hasStatusEffect( 845 ) ) amount = amount * 120 / 100;
    if( m_sourceChara->hasStatusEffect( 159 ) )
      amount = amount * 130 / 100;
    if( m_sourceChara->hasStatusEffect( 317 ) )
      amount = amount * 120 / 100;
    if( m_sourceChara->hasStatusEffect( 791 ) )
      amount = amount * 120 / 100;
    amount = static_cast< uint32_t >( amount * std::max( 0.f, recovery ) );
  }
  if( hitType == Common::TypeRecoverHp || hitType == Common::TypeCriticalRecoverHp )
    amount = palaceAmount( *m_sourceChara, *healingTarget, amount, true );
  const bool healer = m_sourceChara->isPlayer() && m_sourceChara->getRole() == Common::Role::Healer &&
                      actionData->data().Category != static_cast< uint8_t >( Common::ActionCategory::LimitBreak );
  const auto bonus = actionData->data().EffectType == static_cast< uint8_t >( Common::CastType::SingleTarget ) ? 200 : 100;
  // Direct recovery has no attack impact. Preserve the hit type for drains.
  const auto hitEffect = isDirectHpRecovery( hitType, static_cast< uint8_t >( flag ) ) ?
                         0 : std::abs( actionData->data().AttackType );
  nextResult->heal( amount, hitType, hitEffect, flag, aggro, healer ? bonus : 0 );
  addResultToActor( effectTarget, nextResult );
}

void ActionResultBuilder::restoreTP( Entity::CharaPtr& effectTarget, uint16_t amount )
{
  auto result = make_ActionResult( m_sourceChara, m_sourceChara );
  result->heal( amount, Common::TypeRecoverTp, 0, Common::ActionResultFlag::EffectOnSource, 0.f );
  addResultToActor( effectTarget, result );
}

void ActionResultBuilder::restoreMP( Entity::CharaPtr& target, Entity::CharaPtr& restoringTarget, uint32_t amount, Common::ActionResultFlag flag )
{
  ActionResultPtr nextResult = make_ActionResult( m_sourceChara, restoringTarget );// restore mp source actor
  nextResult->restoreMP( amount, flag );
  addResultToActor( target, nextResult );
}

namespace
{
  bool triggersSpikes( Entity::Player& attacker, Entity::Chara& defender, uint32_t id, int range, uint8_t attackType )
  {
    constexpr uint16_t BlazeSpikes = 197, IceSpikes = 198, ShockSpikes = 199;
    if( !defender.isBattleNpc() || ( !defender.hasStatusEffect( IceSpikes ) && !defender.hasStatusEffect( BlazeSpikes ) &&
                                     !defender.hasStatusEffect( ShockSpikes ) ) ||
        defender.getInvincibilityType() == Common::InvincibilityIgnoreDamage )
      return false;
    // Weapon attacks can inherit their range from the equipped weapon.
    if( id == 8 || range > 3 || ( id != 7 &&
        ( attackType < static_cast< uint8_t >( Common::ActionType::Slashing ) ||
          attackType > static_cast< uint8_t >( Common::ActionType::Blunt ) ) ) )
      return false;
    auto weapon = attacker.getEquippedWeapon();
    if( weapon && ( weapon->getCategory() == Common::ItemUICategory::ArchersArm ||
                    weapon->getCategory() == Common::ItemUICategory::MachinistsArm ) )
      return false;
    return Common::Util::distance( attacker.getPos(), defender.getPos() ) <=
           3.f + attacker.getRadius() + defender.getRadius();
  }
}

void ActionResultBuilder::fixedDamage( Entity::CharaPtr& target, uint32_t amount )
{
  auto result = make_ActionResult( m_sourceChara, target );
  result->damage( amount, Common::TypeDamageHp, 0, Common::ActionResultFlag::None, m_aggroModifier );
  addResultToActor( target, result );
}

void ActionResultBuilder::damage( Entity::CharaPtr& effectTarget, Entity::CharaPtr& damagingTarget, uint32_t amount, Common::CalcResultType hitType, Common::ActionResultFlag flag )
{
  m_applyHealAggro = false; // Heal as a secondary effect does not apply aggro
  m_applyStatusAggro = false; // Status effects only apply aggro if there is no damage or heal from the action itself
  amount = palaceAmount( *m_sourceChara, *damagingTarget, amount, false );
  auto recipient = damagingTarget;
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto actionData = exdData.getRow< Excel::Action >( m_actionId );
  // -1 inherits the weapon's attack type. Taking its absolute value would
  // report every Bootshine, spear thrust and arrow as a slashing hit.
  auto attackType = actionData->data().AttackType;
  if( attackType == static_cast< int8_t >( Common::ActionType::WeaponOverride ) )
  {
    attackType = static_cast< int8_t >( Common::ActionType::Slashing );
    if( auto player = m_sourceChara->getAsPlayer() )
      if( auto weapon = player->getEquippedWeapon() )
        if( auto item = exdData.getRow< Excel::Item >( weapon->getId() ) )
          attackType = item->data().AttackType;
  }
  if( m_sourceChara->isBattleNpc() && damagingTarget->isPlayer() )
  {
    auto pTarget = damagingTarget->getAsPlayer();
    const bool physical = attackType >= static_cast< int8_t >( Common::ActionType::Slashing ) &&
                          attackType <= static_cast< int8_t >( Common::ActionType::Blunt );
    if( physical )
    {
      // Resolve Cover once, before the defender's mitigation and shield rolls.
      if( auto covered = pTarget->getStatusEffectById( 81 ) )
      {
        auto guard = covered->getSrcActor()->getAsPlayer();
        if( guard && guard->isAlive() && guard->hasStatusEffect( 80 ) && guard->getPartyId() &&
            guard->getPartyId() == pTarget->getPartyId() && guard->canResolveAction( *pTarget ) &&
            guard->getTerritoryId() == pTarget->getTerritoryId() &&
            Common::Util::distance( guard->getPos(), pTarget->getPos() ) < 10.f )
        {
          pTarget = guard;
          recipient = guard;
          if( actionData->data().EffectType == static_cast< uint8_t >( Common::CastType::SingleTarget ) )
            m_mainTarget = guard->getId();
        }
      }
    }
    // Cover can change the recipient after the attacker has already rolled a critical hit.
    // Undo that multiplier before defence, then allow the ordinary block/parry roll.
    if( hitType == Common::TypeCriticalDamageHp && pTarget->hasStatusEffect( 73 ) )
    {
      amount = static_cast< uint32_t >( std::round( amount / Math::CalcStats::criticalHitBonus( *m_sourceChara ) ) );
      hitType = Common::TypeDamageHp;
    }
    amount = Math::CalcStats::calcBNpcDamageTaken( *m_sourceChara, *pTarget, amount, attackType );
    if( hitType == Common::TypeDamageHp && physical )
    {
      auto roll = Common::Service< Common::Random::RNGMgr >::ref().getRandGenerator< float >( 0, 100 );
      if( ( pTarget->hasStatusEffect( 99 ) || pTarget->hasStatusEffect( 813 ) || m_sourceChara->hasStatusEffect( 15 ) ) &&
          actionData->data().EffectType == static_cast< uint8_t >( Common::CastType::SingleTarget ) &&
          roll.next() < pTarget->getModifier( Common::ParamModifier::Evasion ) + ( m_sourceChara->hasStatusEffect( 15 ) ? 10 : 0 ) )
      {
        pTarget->setHaymakerUntil( Common::Util::getTimeMs() + 5000 );
        auto miss = make_ActionResult( m_sourceChara, recipient );
        miss->damage( 0, Common::TypeMiss, attackType, flag, 0.f );
        addResultToActor( recipient, miss );
        return;
      }
      const float block = roll.next();
      hitType = Math::CalcStats::resolvePhysicalHit( *m_sourceChara, *pTarget, amount, block, roll.next() );
    }
  }
  else if( damagingTarget->isBattleNpc() )
  {
    auto taken = damagingTarget->getModifier( Common::ParamModifier::DamageTakenPercent );
    if( attackType >= static_cast< int8_t >( Common::ActionType::Slashing ) &&
        attackType <= static_cast< int8_t >( Common::ActionType::Blunt ) )
      taken *= m_sourceChara->getModifier( Common::ParamModifier::PhysicalDamagePercent );
    if( attackType >= 1 && attackType <= 3 && damagingTarget->hasStatusEffect( 493 ) ) taken *= 1.1f;
    if( attackType == static_cast< int8_t >( Common::ActionType::Magical ) && damagingTarget->hasStatusEffect( 494 ) ) taken *= 1.1f;
    if( attackType == static_cast< int8_t >( Common::ActionType::Piercing ) )
      taken *= 2.f - damagingTarget->getModifier( Common::ParamModifier::PiercingResistancePercent );
    if( attackType == static_cast< int8_t >( Common::ActionType::Blunt ) )
      taken *= 2.f - damagingTarget->getModifier( Common::ParamModifier::BluntResistancePercent );
    if( attackType == static_cast< int8_t >( Common::ActionType::Slashing ) )
      taken *= 2.f - damagingTarget->getModifier( Common::ParamModifier::SlashingResistancePercent );
    // Armored Livia takes chip damage from ordinary hits. Cannonfire is a fixed result.
    if( damagingTarget->getTerritoryTypeId() == 217 && damagingTarget->getAsBNpc()->getLayoutId() == 4249676 )
      taken *= 0.01f;
    amount = static_cast< uint32_t >( amount * std::max( 0.f, taken ) );
  }
  if( attackType == static_cast< int8_t >( Common::ActionType::Magical ) )
    if( auto foe = recipient->getStatusEffectById( 140 ) )
      amount = amount * ( 100 + foe->getParam() ) / 100;

  if( m_actionId == 3217 && m_sourceChara->isBattleNpc() )
    if( auto fire = recipient->getStatusEffectById( 621 ); fire && fire->getSrcActorId() == m_sourceChara->getId() )
      amount = amount * ( 100 + 20 * fire->getParam() ) / 100;

  // Repeat only the primary damage result. The script, TP cost and
  // secondary effects are evaluated once, including for Iron Jaws.
  unsigned strikes = 1;
  if( amount && hitType == Common::TypeDamageHp && m_sourceChara->isPlayer() &&
      actionData->data().Category == static_cast< uint8_t >( Common::ActionCategory::Weaponskill ) &&
      actionData->data().EffectType == static_cast< uint8_t >( Common::CastType::SingleTarget ) &&
      ( m_sourceChara->hasStatusEffect( 128 ) || m_sourceChara->hasStatusEffect( 790 ) ) )
  {
    strikes = m_sourceChara->hasStatusEffect( 128 ) && traitLevel( *m_sourceChara, Common::ClassJob::Archer ) >= 44 ? 3 : 2;
    m_sourceChara->removeStatusEffectById( { 128, 790 } );
  }
  for( unsigned strike = 0; strike < strikes; ++strike )
  {
    auto nextResult = make_ActionResult( m_sourceChara, recipient );
    nextResult->damage( amount, hitType, attackType, flag, m_aggroModifier, actionData->data().Element, m_actionId );
    addResultToActor( recipient, nextResult );
  }

  // Resolve contact once with the direct hit. Building the return hit
  // explicitly keeps it out of the attack and periodic damage pipelines.
  if( amount && ( hitType == Common::TypeDamageHp || hitType == Common::TypeCriticalDamageHp ) &&
      m_sourceChara->isPlayer() &&
      triggersSpikes( *m_sourceChara->getAsPlayer(), *damagingTarget, m_actionId, actionData->data().SelectRange, attackType ) )
  {
    auto attacker = m_sourceChara->getAsPlayer();
    const auto magic = static_cast< uint8_t >( Common::ActionType::Magical );
    const auto raw = 3u + damagingTarget->getEffectiveLevel() / 2;
    const auto spikes = Math::CalcStats::calcBNpcDamageTaken( *damagingTarget, *attacker, raw, magic );
    auto counter = make_ActionResult( damagingTarget, m_sourceChara );
    counter->damage( spikes, Common::TypeDamageHp, magic, Common::ActionResultFlag::Reflected, 1.f );
    addResultToActor( damagingTarget, counter );
  }

  // Bloodbath applies per direct physical hit, including auto-attacks and scripted attacks.
  if( m_sourceChara->isPlayer() && m_sourceChara->hasStatusEffect( 84 ) &&
      attackType >= static_cast< int8_t >( Common::ActionType::Slashing ) &&
      attackType <= static_cast< int8_t >( Common::ActionType::Blunt ) &&
      ( hitType == Common::TypeDamageHp || hitType == Common::TypeCriticalDamageHp ) &&
      damagingTarget->getInvincibilityType() != Common::InvincibilityIgnoreDamage )
  {
    const auto recovered = std::min( amount, damagingTarget->getHp() ) / 4;
    if( recovered )
      heal( damagingTarget, m_sourceChara, recovered, Common::TypeRecoverHp, Common::ActionResultFlag::EffectOnSource );
  }

  // Drain Touch pairs the post-mitigation hit and recovery in one result.
  if( m_actionId == 988 && amount )
    heal( damagingTarget, m_sourceChara, std::min( amount, damagingTarget->getHp() ) / 4,
          Common::TypeRecoverHp, Common::ActionResultFlag::EffectOnSource );

  // Elemental weapon buffs add one separate magic hit. A block on the
  // weapon swing does not block the bonus. Preserve the encounter value
  // for Enthunder and scale ordinary enemies' buffs with their level.
  constexpr uint16_t Enfire = 204, Enaero = 206, Enthunder = 208;
  auto npc = m_sourceChara->getAsBNpc();
  if( npc && m_actionId == npc->getAutoAttackId() && damagingTarget->isPlayer() &&
      ( npc->hasStatusEffect( Enthunder ) || npc->hasStatusEffect( Enfire ) || npc->hasStatusEffect( Enaero ) ) )
  {
    const auto magic = static_cast< uint8_t >( Common::ActionType::Magical );
    const auto raw = npc->hasStatusEffect( Enthunder ) ? 25u : 3u + npc->getEffectiveLevel() / 3;
    const auto bonus = Math::CalcStats::calcBNpcDamageTaken( *npc, *damagingTarget->getAsPlayer(), raw, magic );
    auto elemental = make_ActionResult( m_sourceChara, damagingTarget );
    elemental->damage( bonus, Common::TypeDamageHp, magic, flag, m_aggroModifier );
    addResultToActor( damagingTarget, elemental );
  }
}

void ActionResultBuilder::startCombo( Entity::CharaPtr& target, uint16_t actionId )
{
  ActionResultPtr nextResult = make_ActionResult( m_sourceChara, target );
  nextResult->startCombo( actionId );
  addResultToActor( target, nextResult );
}

void ActionResultBuilder::knockback( Entity::CharaPtr& target, uint32_t kbExdKey, float offset )
{
  if( auto npc = target->getAsBNpc(); npc && npc->hasFlag( Entity::PassiveObject ) )
    return;

  ActionResultPtr nextResult = make_ActionResult( m_sourceChara, target );
  nextResult->knockback( kbExdKey, offset );
  addResultToActor( target, nextResult );
}

void ActionResultBuilder::comboSucceed( Entity::CharaPtr& target )
{
  ActionResultPtr nextResult = make_ActionResult( m_sourceChara, target );
  nextResult->comboSucceed();
  addResultToActor( target, nextResult );
}

void ActionResultBuilder::applyStatusEffect( Entity::CharaPtr& target, uint16_t statusId, uint32_t duration, uint8_t param, bool shouldOverride )
{
  ActionResultPtr nextResult = make_ActionResult( m_sourceChara, target );
  nextResult->applyStatusEffect( statusId, duration, *m_sourceChara, param, m_applyStatusAggro, shouldOverride );
  addResultToActor( target, nextResult );
}

void ActionResultBuilder::applyStatusEffect( Entity::CharaPtr& target, uint16_t statusId, uint32_t duration, uint8_t param, const std::vector< World::Action::StatusModifier >& modifiers,
                                             uint32_t flag, bool statusToSource, bool shouldOverride, const World::Action::GroundAOE& groundAOE )
{
  ActionResultPtr nextResult = make_ActionResult( m_sourceChara, target );
  nextResult->applyStatusEffect( statusId, duration, *m_sourceChara, param, modifiers, flag, statusToSource, m_applyStatusAggro, shouldOverride, groundAOE );
  addResultToActor( target, nextResult );
}

void ActionResultBuilder::applyStatusEffectSelf( uint16_t statusId, uint32_t duration, uint8_t param, bool shouldOverride )
{
  ActionResultPtr nextResult = make_ActionResult( m_sourceChara, m_sourceChara );
  nextResult->applyStatusEffectSelf( statusId, duration, param, m_applyStatusAggro, shouldOverride );
  addResultToActor( m_sourceChara, nextResult );
}

void ActionResultBuilder::applyStatusEffectSelf( uint16_t statusId, uint32_t duration, uint8_t param, const std::vector< World::Action::StatusModifier >& modifiers,
                                                 uint32_t flag, bool shouldOverride, const World::Action::GroundAOE& groundAOE )
{
  ActionResultPtr nextResult = make_ActionResult( m_sourceChara, m_sourceChara );
  nextResult->applyStatusEffectSelf( statusId, duration, param, modifiers, flag, m_applyStatusAggro, shouldOverride, groundAOE );
  addResultToActor( m_sourceChara, nextResult );
}

void ActionResultBuilder::replaceStatusEffect( Sapphire::StatusEffect::StatusEffectPtr& pOldStatus, Entity::CharaPtr& target, uint16_t statusId, uint32_t duration, uint8_t param,
                                               const std::vector< World::Action::StatusModifier >& modifiers, uint32_t flag, bool statusToSource, const World::Action::GroundAOE& groundAOE )
{
  ActionResultPtr nextResult = make_ActionResult( m_sourceChara, target );
  nextResult->replaceStatusEffect( pOldStatus, statusId, duration, *m_sourceChara, param, modifiers, flag, statusToSource, m_applyStatusAggro, groundAOE );
  addResultToActor( target, nextResult );
}

void ActionResultBuilder::replaceStatusEffectSelf( Sapphire::StatusEffect::StatusEffectPtr& pOldStatus, uint16_t statusId, uint32_t duration, uint8_t param,
                                                   const std::vector< World::Action::StatusModifier >& modifiers, uint32_t flag, const World::Action::GroundAOE& groundAOE )
{
  ActionResultPtr nextResult = make_ActionResult( m_sourceChara, m_sourceChara );
  nextResult->replaceStatusEffectSelf( pOldStatus, statusId, duration, param, modifiers, flag, m_applyStatusAggro, groundAOE );
  addResultToActor( m_sourceChara, nextResult );
}

void ActionResultBuilder::revive( Entity::CharaPtr& target )
{
  auto pResult = make_ActionResult( m_sourceChara, target );
  // Recheck the actual spell at impact even if the caster knows two revivals.
  pResult->setHealingSpell( m_actionId, false );
  pResult->revive();
  addResultToActor( target, pResult );
}

void ActionResultBuilder::mount( Entity::CharaPtr& target, uint16_t mountId )
{
  ActionResultPtr nextResult = make_ActionResult( m_sourceChara, target );
  nextResult->mount( mountId );
  addResultToActor( target, nextResult );
}

void ActionResultBuilder::sendActionResults( const std::vector< Entity::CharaPtr >& targetList )
{
  auto inRange = m_sourceChara->getInRangePlayerIds( true );

  // Send once even on a miss. Each packet consumes only the actors it serializes.
  do
  {
    auto packet = createActionResultPacket( targetList );
    server().queueForPlayers( inRange, packet );
  } while( !m_actorResultsMap.empty() );
}

std::shared_ptr< FFXIVPacketBase > ActionResultBuilder::createActionResultPacket( const std::vector< Entity::CharaPtr >& targetList )
{
  auto targetCount = targetList.size();
  auto& taskMgr = Common::Service< World::Manager::TaskMgr >::ref();
  const auto delay = integrityDelayMs( m_sourceChara->isBattleNpc(), m_actionId );

  // need to get actionData
  auto& exdData = Common::Service< Data::ExdData >::ref();

  auto actionData = exdData.getRow< Excel::Action >( m_actionId );
  if( !actionData )
    throw std::runtime_error( "No actiondata found!" );

  if( targetCount > 1 || actionData->data().EffectType != static_cast< uint8_t >( Common::CastType::SingleTarget ) ) // use AoeEffect packets
  {
    // Self-centred attacks name the caster even when everyone dodges.
    const auto mainTarget = m_mainTarget.value_or( targetList.empty() ? Common::INVALID_GAME_OBJECT_ID : targetList.front()->getId() );
    auto actionResult = makeEffectPacket( m_castActorId.value_or( m_sourceChara->getId() ), mainTarget, m_actionId );
    actionResult->setRotation( m_castPosition ? m_castRotation : m_sourceChara->getRotUInt16() );
    actionResult->setRequestId( m_requestId );
    actionResult->setResultId( m_resultId );
    auto pos = m_castPosition.value_or( m_sourceChara->getPos() );
    actionResult->setTargetPosition( pos );
    if( m_ballistaId )
      actionResult->data().BallistaEntityId = *m_ballistaId;


    const bool hitsCaster = std::find( targetList.begin(), targetList.end(), m_sourceChara ) != targetList.end();
    for( auto it = m_actorResultsMap.begin(); it != m_actorResultsMap.end() && actionResult->data().TargetCount < 16; )
    {
      auto& [ actor, actorResultList ] = *it;
      if( actor )
        taskMgr.queueTask( World::makeActionIntegrityTask( m_resultId, m_sourceChara, actor, actorResultList, delay ) );

      for( auto& result : actorResultList )
      {
        const auto& effect = result->getCalcResultParam();
        const bool directHeal = isDirectHpRecovery( effect.Type, effect.Flag );
        const auto target = !directHeal && actor == m_sourceChara && !hitsCaster && !targetList.empty() ?
                            targetList.front() : actor;
        if( target )
          actionResult->addEffect( target->getId(), effect, !directHeal && result->getTarget() == m_sourceChara );
      }
      it = m_actorResultsMap.erase( it );
    }
    return actionResult;
  }
  else  // use Effect for single target
  {
    uint32_t mainTargetId = m_mainTarget.value_or( targetList.empty() ? m_sourceChara->getId() : targetList[ 0 ]->getId() );
    auto actionResult = makeEffectPacket1( m_castActorId.value_or( m_sourceChara->getId() ), mainTargetId, m_actionId );
    if( m_itemKey )
      actionResult->setItemKey( m_itemKey );
    actionResult->setRotation( m_castPosition ? m_castRotation : m_sourceChara->getRotUInt16() );
    actionResult->setRequestId( m_requestId );
    actionResult->setResultId( m_resultId );

    // The target's damage precedes caster effects such as Pugilist forms
    // in the single-target result, regardless of unordered_map iteration.
    const auto append = [&]( auto& entry ) {
      auto& [ actor, actorResultList ] = entry;
      if( actor )
        taskMgr.queueTask( World::makeActionIntegrityTask( m_resultId, m_sourceChara, actor, actorResultList, delay ) );

      for( auto& result : actorResultList )
      {
        const auto& effect = result->getCalcResultParam();
        if( effect.Type == Common::CalcResultType::TypeMount )
        {
          actionResult->setMountKey( static_cast< uint16_t >( effect.Value ) );
          actionResult->addTargetEffect( effect );
          continue;
        }
        const bool directHeal = isDirectHpRecovery( effect.Type, effect.Flag );
        if( !directHeal && result->getTarget() == m_sourceChara &&
            effect.Type != Common::CalcResultType::TypeSetStatusMe )
          actionResult->addSourceEffect( effect );
        else
          actionResult->addTargetEffect( effect );
      }
    };
    const auto primary = targetList.empty() ? m_actorResultsMap.end() : m_actorResultsMap.find( targetList.front() );
    if( primary != m_actorResultsMap.end() )
      append( *primary );
    for( auto it = m_actorResultsMap.begin(); it != m_actorResultsMap.end(); ++it )
      if( it != primary )
        append( *it );

    m_actorResultsMap.clear();
    return actionResult;
  }
}
