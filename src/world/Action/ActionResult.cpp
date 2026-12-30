#include "ActionResult.h"
#include "NpcTiming.h"
#include "Resurrection.h"
#include "Job/Arcanist.h"
#include "Job/DarkKnight.h"
#include "Job/Astrologian.h"
#include <Exd/ExdData.h>
#include <xiv_offline/OfflineParty.h>
#include <cmath>
#include <Math/CalcStats.h>

#include <Service.h>
#include <Manager/PlayerMgr.h>
#include <Manager/TerritoryMgr.h>
#include "Territory/InstanceContent.h"
#include <Manager/StatusEffectMgr.h>
#include <Random/RNGMgr.h>

#include "Actor/Chara.h"
#include "Actor/BNpc.h"
#include "Action.h"
#include <Util/Util.h>
#include <Util/UtilMath.h>
#include "Actor/CombatDamage.h"
#include "Actor/Player.h"
#include "StatusEffect/StatusEffect.h"

#include <Network/CommonActorControl.h>
#include "Network/Util/PacketUtil.h"

#include "Script/ScriptMgr.h"

using namespace Sapphire;
using namespace Sapphire::Common;
using namespace Sapphire::World::Action;


ActionResult::ActionResult( Entity::CharaPtr source, Entity::CharaPtr target ) :
  m_target( std::move( target ) ), m_source( std::move( source ) )
{
  m_result.Arg0 = 0;
  m_result.Arg1 = 0;
  m_result.Arg2 = 0;
  m_result.Value = 0;
  m_result.Padding = 0;
  m_result.Flag = static_cast< uint8_t >( ActionResultFlag::None );
  m_result.Type = CalcResultType::TypeNone;

  m_aggroModifier = 1;
}

Entity::CharaPtr ActionResult::getTarget() const
{
  return m_target;
}

void ActionResult::damage( uint32_t amount, CalcResultType hitType, uint8_t hitEffect, ActionResultFlag flag,
                           float aggroModifier, uint8_t element, uint32_t actionId )
{
  m_damageAction = actionId;
  const auto clamped = std::min< uint32_t >( amount, static_cast< uint32_t >( std::numeric_limits< int16_t >::max() ) );
  m_result.Arg0 = hitEffect;
  m_result.Arg1 = element;
  m_result.Value = static_cast< int16_t >( clamped );
  m_result.Flag = static_cast< uint8_t >( flag );
  m_result.Type = hitType;
  m_aggroModifier = aggroModifier;
}

void ActionResult::heal( uint32_t amount, CalcResultType hitType, uint8_t hitEffect, ActionResultFlag flag,
                         float aggroModifier, uint16_t recoveryBonus )
{
  m_recoveryBonus = recoveryBonus;
  const auto clamped = std::min< uint32_t >( amount, static_cast< uint32_t >( std::numeric_limits< int16_t >::max() ) );
  m_result.Arg0 = hitEffect;
  m_result.Value = static_cast< int16_t >( clamped );
  m_result.Flag = static_cast< uint8_t >( flag );
  m_result.Type = hitType;
  m_aggroModifier = aggroModifier;
}

void ActionResult::restoreMP( uint32_t amount, ActionResultFlag flag )
{
  const auto clamped = std::min< uint32_t >( amount, static_cast< uint32_t >( std::numeric_limits< int16_t >::max() ) );
  m_result.Value = static_cast< int16_t >( clamped );
  m_result.Flag = static_cast< uint8_t >( flag );
  m_result.Type = CalcResultType::TypeRecoverMp;
}

void ActionResult::startCombo( uint16_t actionId )
{
  m_result.Value = static_cast< int16_t >( actionId );
  m_result.Flag = static_cast< uint8_t >( ActionResultFlag::EffectOnSource );
  m_result.Type = CalcResultType::TypeCombo;
}

void ActionResult::knockback( uint32_t kbExdKey, float offset )
{
  m_result.Arg0 = offset;
  m_result.Value = kbExdKey;
  m_result.Type = CalcResultType::TypeKnockBack;
  // Resolve the direction with the damage snapshot. The caster can move
  // before the delayed impact task, particularly when Titan jumps.
  if( m_source && m_target )
  {
    const auto delta = m_target->getPos() - m_source->getPos();
    m_knockbackAngle = std::hypot( delta.x, delta.z ) > 0.001f ?
                       std::atan2( delta.x, delta.z ) : m_source->getRot();
  }
}

void ActionResult::comboSucceed()
{
  // no EffectOnSource flag on this
  m_result.Type = CalcResultType::TypeComboHit;
}

void ActionResult::applyStatusEffect( uint32_t id, int32_t duration, Entity::Chara& source, uint8_t param, bool applyAggro, bool shouldOverride )
{
  m_result.Value = static_cast< int16_t >( id );
  m_result.Arg2 = param;
  m_result.Type = CalcResultType::TypeSetStatus;

  m_bShouldOverride = shouldOverride;
  m_pStatus = Sapphire::StatusEffect::make_StatusEffect( id, source.getAsChara(), m_target, duration, 3000 );
  m_pStatus->setParam( param );

  m_applyStatusAggro = applyAggro;
}

void ActionResult::applyStatusEffect( uint32_t id, int32_t duration, Entity::Chara& source, uint8_t param, const std::vector< StatusModifier >& modifiers,
                                      uint32_t flag, bool statusToSource, bool applyAggro, bool shouldOverride, const World::Action::GroundAOE& groundAOE )
{
  m_result.Value = static_cast< int16_t >( id );
  m_result.Arg2 = param;
  m_result.Type = statusToSource ? CalcResultType::TypeSetStatusMe : CalcResultType::TypeSetStatus;
  if( statusToSource )
    m_result.Flag = static_cast< uint8_t >( ActionResultFlag::EffectOnSource );

  m_bShouldOverride = shouldOverride;
  m_pStatus = Sapphire::StatusEffect::make_StatusEffect( id, source.getAsChara(), m_target, duration, modifiers, groundAOE, flag, 3000 );
  m_pStatus->setParam( param );

  m_applyStatusAggro = applyAggro;
}

void ActionResult::applyStatusEffectSelf( uint32_t id, int32_t duration, uint8_t param, bool applyAggro, bool shouldOverride )
{
  m_result.Value = static_cast< int16_t >( id );
  m_result.Arg2 = param;
  m_result.Type = CalcResultType::TypeSetStatusMe;
  m_result.Flag = static_cast< uint8_t >( ActionResultFlag::EffectOnSource );

  m_bShouldOverride = shouldOverride;
  m_pStatus = Sapphire::StatusEffect::make_StatusEffect( id, m_target, m_target, duration, 3000 );
  m_pStatus->setParam( param );

  m_applyStatusAggro = applyAggro;
}

void ActionResult::applyStatusEffectSelf( uint32_t id, int32_t duration, uint8_t param, const std::vector< World::Action::StatusModifier >& modifiers,
                                          uint32_t flag, bool applyAggro, bool shouldOverride, const World::Action::GroundAOE& groundAOE )
{
  m_result.Value = static_cast< int16_t >( id );
  m_result.Arg2 = param;
  m_result.Type = CalcResultType::TypeSetStatusMe;
  m_result.Flag = static_cast< uint8_t >( Common::ActionResultFlag::EffectOnSource );

  m_bShouldOverride = shouldOverride;
  m_pStatus = Sapphire::StatusEffect::make_StatusEffect( id, m_target, m_target, duration, modifiers, groundAOE, flag, 3000 );
  m_pStatus->setParam( param );

  m_applyStatusAggro = applyAggro;
}

void ActionResult::replaceStatusEffect( Sapphire::StatusEffect::StatusEffectPtr& pOldStatus, uint32_t id, int32_t duration, Entity::Chara& source, uint8_t param,
                                        const std::vector< StatusModifier >& modifiers, uint32_t flag, bool statusToSource, bool applyAggro, const World::Action::GroundAOE& groundAOE )
{
  applyStatusEffect( id, duration, source, param, modifiers, flag, statusToSource, applyAggro, false, groundAOE );
  m_pOldStatus = std::move( pOldStatus );
  m_pStatus->setSlot( m_pOldStatus->getSlot() );
}

void ActionResult::replaceStatusEffectSelf( Sapphire::StatusEffect::StatusEffectPtr& pOldStatus, uint32_t id, int32_t duration, uint8_t param,
                                            const std::vector< World::Action::StatusModifier >& modifiers, uint32_t flag, bool applyAggro, const World::Action::GroundAOE& groundAOE )
{
  applyStatusEffectSelf( id, duration, param, modifiers, flag, applyAggro, false, groundAOE );
  m_pOldStatus = std::move( pOldStatus );
  m_pStatus->setSlot( m_pOldStatus->getSlot() );
}

void ActionResult::revive()
{
  m_result.Type = CalcResultType::TypeRevival;
}

void ActionResult::mount( uint16_t mountId )
{
  m_result.Value = static_cast< int16_t >( mountId );
  m_result.Arg0 = 1;
  m_result.Type = CalcResultType::TypeMount;
}

const Common::CalcResultParam& ActionResult::getCalcResultParam() const
{
  return m_result;
}

const Sapphire::StatusEffect::StatusEffectPtr ActionResult::getStatusEffect() const
{
  return m_pStatus;
}

static void awardLimitBreak( Entity::Chara& target, uint32_t unitsPerBar, uint32_t type )
{
  auto player = target.getAsPlayer();
  if( !player || !player->getPartyId() )
    return;
  auto zone = Common::Service< World::Manager::TerritoryMgr >::ref().getTerritoryByGuId( player->getTerritoryId() );
  auto duty = zone ? zone->getAsInstanceContent() : nullptr;
  auto gauge = duty ? duty->getLimitBreak( *player ) : nullptr;
  if( !gauge || duty->getState() != DutyInProgress || gauge->amount >= gauge->bars * gauge->Bar )
    return;
  gauge->amount = std::min( gauge->bars * gauge->Bar, gauge->amount + unitsPerBar * gauge->bars );
  duty->syncLimitBreak( *gauge, type );
}

namespace
{
  void triggerVeil( const Entity::CharaPtr& source, const Entity::CharaPtr& target )
  {
    auto paladin = target->getAsPlayer();
    auto healer = source->getAsPlayer();
    if( !paladin || !healer || !paladin->hasStatusEffect( 726 ) ||
        ( healer != paladin && ( !paladin->getPartyId() || healer->getPartyId() != paladin->getPartyId() ) ) )
      return;
    paladin->removeSingleStatusEffectById( 726 );
    if( !paladin->getPartyId() )
      return;
    auto& effects = Service< World::Manager::StatusEffectMgr >::ref();
    const auto barrier = static_cast< int32_t >( paladin->getMaxHp() / 10 );
    for( const auto& actor : paladin->getActionTargets( false ) )
    {
      auto member = actor->getAsPlayer();
      if( !member || member == paladin || !member->isAlive() || member->getPartyId() != paladin->getPartyId() ||
          !paladin->canResolveAction( *member ) || Common::Util::distance( member->getPos(), paladin->getPos() ) > 15.f )
        continue;
      member->removeSingleStatusEffectById( 727 );
      const auto flags = static_cast< uint32_t >( StatusEffectFlag::BuffCategory ) |
                         static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath );
      effects.applyStatusEffect( target, member, 727, 30000, 0, {}, flags, false );
      if( auto shield = member->getStatusEffectById( 727 ) )
        shield->setModifier( ParamModifier::DamageBarrier, barrier );
    }
  }
}

void ActionResult::execute()
{
  const bool revival = m_result.Type == CalcResultType::TypeRevival;
  if( !m_target || ( !revival && !m_target->isAlive() ) ||
      ( m_source && !m_source->canResolveAction( *m_target, revival ) ) )
    return;

  if( m_source && m_source->isBattleNpc() && ( m_result.Type == TypeCriticalDamageHp || m_result.Type == TypeCriticalRecoverHp ) )
  {
    auto pet = m_source->getAsBNpc();
    if( auto owner = pet->getBuddyOwner(); owner && owner->summon().actorId() == pet->getId() &&
        owner->getEffectiveLevel() >= 24 && Arcanist::roll( 20 ) )
      Service< World::Manager::StatusEffectMgr >::ref().applyStatusEffectSelf( owner, 294, 8000, 0, {}, Arcanist::buff, true );
  }
  switch( m_result.Type )
  {
    case CalcResultType::TypeCombo:
      if( m_source == m_target && m_source->isPlayer() &&
          ( m_result.Value == 165 || m_result.Value == 170 || m_result.Value == 180 ) )
      {
        auto owner = m_source->getAsPlayer();
        owner->summon().execute( *owner, m_result.Value, m_target );
      }
      break;
    case CalcResultType::TypeKnockBack:
    {
      // The client moves its own actor from the effect packet and reports the
      // resulting position. Server-controlled players need a matching move.
      if( !m_source || !m_target->isPlayer() || !OfflineParty::isCompanion( m_target->getId() ) || !m_target->isAlive() )
        break;
      auto& exd = Service< Data::ExdData >::ref();
      // The packed Knockback struct targets a different sheet revision.
      auto& sheet = exd.getExdData()->get_category( "Knockback" ).get_data( xiv::exd::Language::en );
      const auto& rows = sheet.get_rows();
      const auto it = rows.find( m_result.Value );
      if( it == rows.end() || it->second.empty() )
        break;
      const auto distance = std::visit( []( auto value ) -> float {
        if constexpr( std::is_arithmetic_v< decltype( value ) > )
          return static_cast< float >( value );
        return 0.f;
      }, it->second.front() ) - m_result.Arg0;
      if( distance > 0.f )
      {
        auto pos = m_target->getPos();
        pos.x += std::sin( m_knockbackAngle ) * distance;
        pos.z += std::cos( m_knockbackAngle ) * distance;
        OfflineParty::displace( *m_target->getAsPlayer(), pos, true );
      }
      break;
    }

    case CalcResultType::TypeRevival:
    {
      if( m_source )
        Resurrection::offer( *m_source, *m_target, m_healingSpell );
      break;
    }

    case CalcResultType::TypeGuard:
    case CalcResultType::TypeParry:
    case CalcResultType::TypeDamageHp:
    case CalcResultType::TypeCriticalDamageHp:
    {
      auto& scriptMgr = Common::Service< Scripting::ScriptMgr >::ref();
      const auto statusEffects = m_target->getStatusEffectMap();

      // Resolve barriers at impact. A cancelled action must not spend a shield.
      auto damage = static_cast< uint32_t >( m_result.Value );
      // Untyped fixed damage and scripted deaths bypass tank cooldowns.
      const bool ordinary = m_target->isPlayer() && m_source->isBattleNpc() && m_result.Arg0 != 0;
      if( ordinary && m_target->hasStatusEffect( 82 ) )
        damage = 0;
      if( ordinary && m_result.Type == TypeGuard && m_target->hasStatusEffect( 728 ) )
      {
        m_target->removeSingleStatusEffectById( 728 );
        m_target->restoreMP( m_target->getMaxMp() / 10 );
      }
      const bool magical = m_result.Arg0 == static_cast< uint8_t >( Common::ActionType::Magical );
      if( ordinary && magical && ( m_target->hasStatusEffect( 746 ) || m_target->hasStatusEffect( 812 ) ) )
        damage = damage * ( m_target->hasStatusEffect( 812 ) ? 70 : 85 ) / 100;
      if( ordinary && m_result.Type == TypeParry ) DarkKnight::parry( *m_target->getAsPlayer() );
      if( magical && m_target->hasStatusEffect( 170 ) )
        damage = damage * 80 / 100;
      if( auto pet = m_target->getAsBNpc(); pet && Entity::SummonedPet::identify( *pet ) )
        damage = static_cast< uint32_t >( damage * pet->getModifier( ParamModifier::DamageTakenPercent ) );
      for( const auto& [ slot, pEffect ] : statusEffects )
      {
        if( !damage )
          break;
        const auto& modifiers = pEffect->getModifiers();
        if( ( pEffect->getId() == 169 || pEffect->getId() == 488 ) && ( m_result.Arg0 < 1 || m_result.Arg0 > 3 ) )
          continue;
        auto it = modifiers.find( Common::ParamModifier::DamageBarrier );
        if( magical && it == modifiers.end() )
          it = modifiers.find( Common::ParamModifier::MagicBarrier );
        if( it == modifiers.end() || it->second <= 0 || m_target->getStatusEffectById( pEffect->getId() ) != pEffect )
          continue;

        const auto remaining = static_cast< uint32_t >( it->second );
        const auto absorbed = std::min( damage, remaining );
        damage -= absorbed;
        // Breaking a previous barrier can shift this effect to another slot.
        if( absorbed == remaining )
          m_target->removeStatusEffect( pEffect->getSlot() );
        else
          pEffect->setModifier( it->first, remaining - absorbed );
      }
      int32_t aggro = Sapphire::Math::CalcStats::calcAggro( *m_source, m_result.Value, m_aggroModifier );
      const auto hp = m_target->getHp();
      if( ordinary && hp && m_target->hasStatusEffect( 409 ) )
        damage = std::min( damage, hp - 1 );
      if( ordinary && hp && damage >= hp ) DarkKnight::survive( m_target, damage );
      Entity::applyCombatDamage( *m_target, m_source, damage, aggro, false );
      if( ordinary && damage && m_target->isAlive() && m_target->hasStatusEffect( DarkKnight::Price ) )
        DarkKnight::restore( *m_target, 5 );
      if( damage && hp > m_target->getHp() && m_source->isPlayer() && m_target->isBattleNpc() &&
          m_result.Flag != static_cast< uint8_t >( ActionResultFlag::Reflected ) )
      {
        // A hit on a Carpet Bomb pushes that bomb away from the attacker.
        // Giant Bomb is a separate, stationary damage check.
        if( m_target->getTerritoryTypeId() == 362 && m_target->getAsBNpc()->getLayoutId() == 4621582 &&
            m_target->isAlive() && !m_target->getCurrentAction() )
          m_target->knockback( m_source->getPos(), 12.f );
        // Mercy Stroke rewards the actual killing blow after absorption and invulnerability.
        if( m_damageAction == 36 && !m_target->isAlive() && m_source->isAlive() )
        {
          const auto recovery = m_source->getMaxHp() / 5;
          m_source->heal( recovery, false );
          Network::Util::Packet::sendActorControl( m_source->getInRangePlayerIds( true ), m_source->getId(),
                                                   Network::ActorControl::LogHpRecovery, m_damageAction, recovery );
          Network::Util::Packet::sendHudParam( *m_source );
        }
        if( m_result.Arg0 >= 1 && m_result.Arg0 <= 3 && m_source->hasStatusEffect( DarkKnight::Weapon ) )
          DarkKnight::restore( *m_source, 3 );
        if( auto fire = Arcanist::owned( *m_source, *m_target, 861 ) )
          fire->accumulate( hp - m_target->getHp() );
      }
      if( damage && m_source->isBattleNpc() && m_source->isAlive() && m_result.Arg0 >= 1 && m_result.Arg0 <= 3 &&
          m_result.Flag != static_cast< uint8_t >( ActionResultFlag::Reflected ) && m_target->hasStatusEffect( 313 ) )
      {
        const auto counter = Math::CalcStats::calcActionDamage( *m_target, 50, Common::BaseParam::Strength,
                                                               m_target->getPhysicalWeaponDamage() );
        Entity::applyCombatDamage( *m_source, m_target, static_cast< uint32_t >( counter.first ), 1, true );
      }
      if( ordinary && damage && m_source->isAlive() && m_target->hasStatusEffect( 185 ) && Arcanist::roll( 20 ) )
      {
        auto& effects = Service< World::Manager::StatusEffectMgr >::ref();
        effects.applyStatusEffect( m_target, m_source, 186, 20000, 0,
          { { ParamModifier::DamageDealtPercent, -10 } }, 32770, true );
      }
      if( hp && damage >= hp && m_target->getHp() == 1 && m_target->getInvincibilityType() == InvincibilityStayAlive )
        awardLimitBreak( *m_target, 500, 3 );
      // The integrity packet reports the original defender's HP. A return hit
      // changes the attacker's HP in the same packet group.
      if( m_result.Flag == static_cast< uint8_t >( ActionResultFlag::Reflected ) && m_target->getHp() < hp )
      {
        Network::Util::Packet::sendHudParam( *m_target );
        // Shock Spikes can stun on a damaging return hit. Never roll on a blocked or cancelled hit.
        if( m_target->isAlive() && m_source->hasStatusEffect( 199 ) && !m_target->hasStatusEffect( 2 ) &&
            Service< Common::Random::RNGMgr >::ref().getRandGenerator< int >( 1, 100 ).next() <= 10 )
        {
          constexpr auto flags = static_cast< uint32_t >( StatusEffectFlag::DebuffCategory ) |
                                 static_cast< uint32_t >( StatusEffectFlag::LockActions ) |
                                 static_cast< uint32_t >( StatusEffectFlag::LockControl ) |
                                 static_cast< uint32_t >( StatusEffectFlag::LockMovement ) |
                                 static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath );
          Service< World::Manager::StatusEffectMgr >::ref().applyStatusEffect( m_source, m_target, 2, 2000, 0, {}, flags, false );
        }
      }
      if( m_target->getHp() < hp && m_target->isAlive() )
      {
        for( const auto& [ slot, status ] : statusEffects )
          if( m_target->getStatusEffectById( status->getId() ) == status )
            scriptMgr.onPlayerHit( m_target, *status );
        m_target->removeSingleStatusEffectById( 3 );
      }
      break;
    }

    case CalcResultType::TypeRecoverHp:
    case CalcResultType::TypeCriticalRecoverHp:
    {
      const auto hp = m_target->getHp();
      m_target->heal( m_result.Value, false );
      if( hp && m_target->isAlive() && m_source->isPlayer() && m_healingSpell >= 3594 && m_healingSpell <= 3610 )
        Astrologian::healed( m_source, m_target, m_healingSpell, m_result.Value );
      if( ( m_healingSpell == 185 || m_healingSpell == 186 ) && hp && m_target->isAlive() )
      {
        const auto criticalAdlo = m_healingSpell == 185 && m_result.Type == TypeCriticalRecoverHp;
        const auto amount = m_result.Value * ( criticalAdlo ? 2 : 1 );
        if( m_emergencyTactics )
          m_target->heal( amount, false );
        else
          Arcanist::shield( m_source, m_target, amount, 30000 );
      }
      if( m_healingSpell && m_target->getHp() > hp )
      {
        triggerVeil( m_source, m_target );
        if( m_healingSpell == 3541 && m_source != m_target && m_source->isPlayer() && m_target->isPlayer() &&
            m_source->getAsPlayer()->getPartyId() &&
            m_source->getAsPlayer()->getPartyId() == m_target->getAsPlayer()->getPartyId() )
          m_source->heal( ( m_target->getHp() - hp ) / 2 );
      }
      if( m_recoveryBonus && m_target->isPlayer() && hp && hp <= m_target->getMaxHp() / 10 && m_target->getHp() > hp &&
          m_source->getAsPlayer()->getPartyId() == m_target->getAsPlayer()->getPartyId() )
        awardLimitBreak( *m_target, m_recoveryBonus, 1 );

      if( m_aggroModifier != 0 )
      {
        int32_t aggro = Sapphire::Math::CalcStats::calcAggro( *m_source, m_result.Value, m_aggroModifier );
        Entity::applyHealingEnmity( m_source, m_target, aggro );
      }
      break;
    }

    case CalcResultType::TypeRecoverTp:
      m_target->setTp( m_target->getTp() + m_result.Value );
      break;

    case CalcResultType::TypeRecoverMp:
    {
      m_target->restoreMP( m_result.Value );
      break;
    }

    case CalcResultType::TypeSetStatus:
    case CalcResultType::TypeSetStatusMe:
    {
      if( m_target->isBattleNpc() && m_target->hasStatusEffect( 187 ) )
        switch( m_result.Value )
        {
          case 2: case 3: case 13: case 14: case 17: case 181: case 240: return;
        }
      // Resolve control at impact. A cancelled attack cannot interrupt a
      // cast or consume resistance, and two simultaneous hits share one stun.
      const bool control = m_result.Value == 2 || m_result.Value == 3 || m_result.Value == 7;
      auto enemy = m_target->getAsBNpc();
      if( control && enemy && ( m_source->isPlayer() ||
          ( m_source->isBattleNpc() && m_source->getAsBNpc()->getBuddyOwner() ) ) )
      {
        if( !enemy->isAlive() || enemy->hasStatusEffect( m_result.Value ) )
          break;
        const auto cast = enemy->getCurrentAction();
        // A stun launched before the cast can arrive during its windup.
        if( ( cast && resistsCastControl( cast->getId(), enemy->getTerritoryTypeId() ) ) ||
            ( enemy->getRank() && ( !cast || cast->getId() != 430 ) ) )
          break;
        const auto now = Common::Util::getTimeMs();
        if( m_result.Value == 2 )
        {
          const auto duration = enemy->stunDurationMs( m_pStatus->getDuration(), now );
          if( !duration )
            break;
          m_pStatus->setDuration( duration );
        }
        enemy->addStatusEffectById( m_pStatus );
        if( enemy->getStatusEffectById( m_result.Value ) != m_pStatus )
          break;
        if( m_result.Value == 2 )
          enemy->recordStun( now );
        if( cast && cast->getCastTimeRest() && !cast->isInterrupted() &&
            ( m_result.Value != 7 || cast->isSpell() || cast->getId() == 430 ) )
          cast->setInterrupted( Common::ActionInterruptType::RegularInterrupt );
        if( m_applyStatusAggro )
          enemy->onActionHostile( m_source, Sapphire::Math::CalcStats::calcStatusAggro( *m_source ) );
        break;
      }
      // Several Seedlings can strike before the first integrity task runs.
      // Resolve Burrs against the live stack, including hits from other casters.
      if( ( m_result.Value == 302 || m_result.Value == 303 ) && m_source->isBattleNpc() )
      {
        if( !m_target->isAlive() )
          break;
        auto old = m_target->getStatusEffectById( m_result.Value );
        const auto stacks = std::min< uint16_t >( 9, old ? old->getParam() + 1 : 1 );
        m_pStatus->setParam( stacks );
        if( old )
          m_target->replaceSingleStatusEffect( old->getSlot(), m_pStatus );
        else
          m_target->addStatusEffectById( m_pStatus );
        const auto tick = m_pStatus->getTickEffect();
        if( tick.first == Common::ParamModifier::TickDamage )
          m_pStatus->registerTickEffect( tick.first, tick.second * stacks );
        break;
      }
      // Thunder ranks share one DoT slot per caster. Other casters keep their ticks.
      if( m_source->isPlayer() && m_target->isBattleNpc() && m_result.Value >= 161 && m_result.Value <= 163 )
        for( auto id : { 161, 162, 163 } )
          if( id != m_result.Value )
            if( auto old = Arcanist::owned( *m_source, *m_target, id ) )
              m_target->removeStatusEffect( old->getSlot() );
      // Re-resolve the caster's slot at impact. A spread DoT can have a different
      // potency from a direct application, even when its status ID is identical.
      const bool handledDot = m_source->isPlayer() && ( ( m_result.Value >= 161 && m_result.Value <= 163 ) ||
          m_result.Value == 106 || m_result.Value == 244 || m_result.Value == 246 || m_result.Value == 492 || m_result.Value == 508 ||
          m_result.Value == 124 || m_result.Value == 129 || m_result.Value == 179 || m_result.Value == 180 ||
          m_result.Value == 188 || m_result.Value == 189 ) && m_target->isBattleNpc();
      if( handledDot )
      {
        if( auto current = Arcanist::owned( *m_source, *m_target, m_result.Value ) )
          m_target->replaceSingleStatusEffect( current->getSlot(), m_pStatus );
        else
          m_target->addStatusEffectById( m_pStatus );
      }
      else if( m_bShouldOverride )
      {
        for( auto const& entry : m_target->getStatusEffectMap() )
        {
          auto statusEffect = entry.second;
          if( statusEffect->getId() == m_result.Value && statusEffect->getSrcActorId() == m_pStatus->getSrcActorId() )
          {
            statusEffect->refresh( m_pStatus->getDuration() );
            m_pStatus = statusEffect;

            Network::Util::Packet::sendHudParam( *m_target );

            if( m_applyStatusAggro )
            {
              auto aggro = Sapphire::Math::CalcStats::calcStatusAggro( *m_source );
              if( m_pStatus->getFlag() & static_cast< uint8_t >( StatusEffectFlag::BuffCategory ) )
              {
                splitAggroApplication( aggro );
              }
              else if( m_pStatus->getFlag() & static_cast< uint8_t >( StatusEffectFlag::DebuffCategory ) )
              {
                m_target->onActionHostile( m_source, aggro );
              }
            }
            return;
          }
        }
      }

      // The slot captured at cast time may now hold an entirely different effect.
      if( !handledDot )
      {
        if( m_pOldStatus && m_target->getStatusEffectById( m_pOldStatus->getId() ) == m_pOldStatus )
          m_target->replaceSingleStatusEffect( m_pOldStatus->getSlot(), m_pStatus );
        else if( !m_bShouldOverride )
          m_target->addStatusEffectByIdIfNotExist( m_pStatus );
        else
          m_target->addStatusEffectById( m_pStatus );
      }

      if( m_applyStatusAggro )
      {
        auto aggro = Sapphire::Math::CalcStats::calcStatusAggro( *m_source );
        if( m_pStatus->getFlag() & static_cast< uint8_t >( StatusEffectFlag::BuffCategory ) )
        {
          splitAggroApplication( aggro );
        }
        else if( m_pStatus->getFlag() & static_cast< uint8_t >( StatusEffectFlag::DebuffCategory ) )
        {
          m_target->onActionHostile( m_source, aggro );
        }
      }
      break;
    }

    case CalcResultType::TypeMount:
    {
      auto pPlayer = m_target->getAsPlayer();
      // A completed mount action sheathes the weapon before changing mode.
      pPlayer->setStance( Stance::Passive );
      Network::Util::Packet::sendActorControl( *pPlayer, pPlayer->getId(), Network::ActorControl::ToggleWeapon, Stance::Passive, 1 );
      pPlayer->setMount( m_result.Value );
      break;
    }

    default:
      break;
  }
}

void ActionResult::splitAggroApplication( float aggro )
{
  auto hateList = m_target->getHateList();
  // avoid division by 0
  if( hateList.empty() )
    return;

  aggro = aggro / hateList.size();
  for( auto entry : hateList )
  {
    if( entry && entry->isAlive() )
    {
      entry->onActionHostile( m_source, aggro );
    }
  }
}
