#include "Action.h"
#include "Positionals.h"
#include "Job/Traits.h"
#include "Job/Arcanist.h"
#include "Job/BlackMagic.h"
#include "Job/Monk.h"
#include "Job/Ninja.h"
#include "Job/Dragoon.h"
#include "Job/Astrologian.h"
#include "Job/DarkKnight.h"
#include "Job/Machinist.h"
#include "Job/Warrior.h"
#include "CommonAction.h"
#include "Resurrection.h"

#include <Inventory/Item.h>
#include <xiv_offline/OfflineParty.h>
#include <Random/RNGMgr.h>

#include <Exd/ExdData.h>
#include <Util/Util.h>
#include <Util/UtilMath.h>
#include "NpcTiming.h"
#include "Common.h"
#include "Script/ScriptMgr.h"

#include <Math/CalcStats.h>

#include "Actor/Player.h"
#include "Actor/BNpc.h"

#include "Territory/Territory.h"
#include "Navi/NaviProvider.h"
#include "Encounter/Encounter.h"
#include "Encounter/Timepoint.h"
#include "Territory/InstanceContent.h"

#include "Manager/PlayerMgr.h"
#include "Manager/MgrUtil.h"
#include "Manager/TerritoryMgr.h"

#include "Session.h"
#include "Network/GameConnection.h"
#include <Network/CommonActorControl.h>
#include "Network/PacketWrappers/ActorCastPacket.h"
#include "Network/PacketWrappers/EffectPacket1.h"
#include "Network/PacketWrappers/ActorControlPacket.h"
#include "Network/PacketWrappers/ActorControlSelfPacket.h"
#include "Network/PacketWrappers/ActorControlTargetPacket.h"
#include "Network/Util/PacketUtil.h"
#include "Territory/HowlingEye.h"

#include <Logging/Logger.h>

#include <Util/ActorFilter.h>
#include <Service.h>
#include "WorldServer.h"

#include "StatusEffect/StatusEffect.h"

#include "AI/TargetHelper.h"

using namespace Sapphire;
using namespace Sapphire::Common;
using namespace Sapphire::Network;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::Network::ActorControl;
using namespace Sapphire::World;
using namespace Sapphire::World::Manager;
using Sapphire::World::Action::RequestFailure;

namespace
{
  void updateJobTiming( Entity::Chara& caster, uint32_t id, ActionCategory category, uint32_t baseCast,
                        uint32_t baseRecast, uint32_t& cast, uint32_t& recast )
  {
    using namespace Sapphire::World::Action;
    if( !caster.isPlayer() ) return;
    if( id == 129 && traitLevel( caster, ClassJob::Conjurer ) >= 36 )
      cast = Math::CalcStats::actionTimeMs( caster, category, 2500 );
    if( Machinist::shot( id ) )
    {
      const bool rapid = caster.hasStatusEffect( Machinist::Rapid );
      const bool instant = rapid || ( id == 2868 && caster.hasStatusEffect( 856 ) ) ||
                           ( id == 2873 && caster.hasStatusEffect( 857 ) );
      cast = !instant && caster.hasStatusEffect( Machinist::Gauss ) ?
        Math::CalcStats::actionTimeMs( caster, category, 1500 ) : 0;
      recast = rapid ? 1500 : Math::CalcStats::actionTimeMs( caster, category, baseRecast );
    }
    if( category == ActionCategory::Spell && caster.getClass() == ClassJob::Astrologian )
    {
      cast = Math::CalcStats::actionTimeMs( caster, category, baseCast );
      if( caster.hasStatusEffect( 841 ) ) cast = cast > 2500 ? cast - 2500 : 0;
      if( id == 3610 && caster.hasStatusEffect( 815 ) ) cast = 0;
    }
  }
}
Action::Action::Action( Entity::CharaPtr caster, uint32_t actionId, uint32_t requestId ) :
  Action( std::move( caster ), actionId, requestId, nullptr )
{
}

Action::Action::Action( Entity::CharaPtr caster, uint32_t actionId, uint32_t requestId,
                        std::shared_ptr< Excel::ExcelStruct< Excel::Action > > actionData ) :
  m_pSource( std::move( caster ) ),
  m_actionData( std::move( actionData ) ),
  m_id( actionId ),
  m_targetId( 0 ),
  m_startTime( 0 ),
  m_interruptType( Common::ActionInterruptType::None ),
  m_requestId( requestId ),
  m_actionKind( Common::ActionKind::ACTION_KIND_NORMAL )
{
}

uint32_t Action::Action::getId() const
{
  return m_id;
}

uint32_t Action::Action::getResultId() const
{
  return m_resultId;
}

std::shared_ptr< Excel::ExcelStruct< Excel::Action > > Action::Action::getActionData() const
{
  return m_actionData;
}

static bool isTailDrive( const Entity::Chara& source, uint32_t action )
{
  return source.isBattleNpc() && ( ( action == 1073 && source.getTerritoryTypeId() == 167 ) ||
                                   ( action == 2132 && source.getTerritoryTypeId() == 360 ) ||
                                   ( action == 2313 && source.getTerritoryTypeId() == 365 ) );
}

bool Action::Action::init( uint16_t fallbackPotency, const ActionEntry* enemySkill )
{
  // The client may send the shared button or its current replacement.
  // Resolve before reading target flags, range, cooldown and animation.
  if( auto player = m_pSource->getAsPlayer(); player && ( m_id == 2260 || m_id == 3546 ) )
  {
    if( m_id == 2260 )
    {
      m_id = Ninja::resolve( Ninja::sequence( *player ) );
      if( !m_id ) return false;
    }
    else if( player->hasStatusEffect( Monk::FifthChakra ) )
      m_id = 3547;
    if( m_id == 2269 || m_id == 2270 || m_id == 2272 || m_id == 3546 )
      m_targetId = player->getId();
    else if( !m_targetId || m_targetId == player->getId() || m_targetId == INVALID_GAME_OBJECT_ID ||
             m_targetId == INVALID_GAME_OBJECT_ID64 )
      m_targetId = player->getTargetId();
    m_actionData.reset();
  }
  if( auto player = m_pSource->getAsPlayer(); player && ( m_id == 3590 || m_id == 3592 ) )
  {
    m_id = Astrologian::resolve( *player, m_id );
    m_actionData.reset();
    if( Astrologian::card( m_id ) && ( !m_targetId || m_targetId == INVALID_GAME_OBJECT_ID64 ) )
      m_targetId = player->getId();
  }
  if( !m_actionData )
  {
    // need to get actionData
    auto& exdData = Common::Service< Data::ExdData >::ref();

    auto actionData = exdData.getRow< Excel::Action >( m_id );
    if( !actionData )
      throw std::runtime_error( "No actiondata found!" );

    m_actionData = actionData;
  }
  auto& teriMgr = Common::Service< Manager::TerritoryMgr >::ref();
  auto zone = teriMgr.getTerritoryByGuId( m_pSource->getTerritoryId() );
  m_resultId = zone->getNextActionResultId();

  m_category = static_cast< Common::ActionCategory >( m_actionData->data().Category );
  m_castTimeMs = Math::CalcStats::actionTimeMs( *m_pSource, m_category, m_actionData->data().CastTime * 100 );
  m_recastTimeMs = Math::CalcStats::actionTimeMs( *m_pSource, m_category, m_actionData->data().RecastTime * 100 );
  m_cooldownGroup = m_actionData->data().RecastGroup;
  m_range = m_actionData->data().SelectRange;
  m_effectRange = m_actionData->data().EffectRange;
  // Lahabrea's five-second Shadow Flare has no radius in the 3.3 sheet,
  // but a single cast hits the party throughout the last room.
  if( m_id == 1377 && m_pSource->isBattleNpc() && m_pSource->getTerritoryTypeId() == 224 )
    m_effectRange = 40;
  m_effectWidth = m_actionData->data().EffectWidth;
  m_castType = static_cast< Common::CastType >( m_actionData->data().EffectType );
  m_aspect = static_cast< Common::ActionAspect >( m_actionData->data().Element );

  // todo: move this to bitset
  m_canTargetSelf = m_actionData->data().SelectMyself;
  m_canTargetParty = m_actionData->data().SelectParty;
  m_canTargetFriendly = m_actionData->data().SelectAlliance;
  m_canTargetHostile = m_actionData->data().SelectEnemy;
  m_canTargetDead = m_castType == CastType::SingleTarget && m_actionData->data().SelectCorpse == 1;

  if( m_range == -1 )
  {
    auto role = Entity::Chara::getClassJobRole( static_cast< ClassJob >( m_actionData->data().UseClassJob ) );
    if( role == Role::None )
      role = m_pSource->getRole();
    m_range = role == Role::RangedPhysical ? 25 : 3;
  }

  m_primaryCostType = static_cast< Common::ActionPrimaryCostType >( m_actionData->data().CostType );
  m_primaryCost = m_actionData->data().CostValue;
  // The client may send the owner or the pet for pet-only support skills.
  if( auto owner = m_pSource->getAsPlayer(); owner && ( getId() == 171 || getId() == 176 || getId() == 183 ) &&
      ( !m_targetId || m_targetId == owner->getId() || m_targetId == Common::INVALID_GAME_OBJECT_ID ||
        m_targetId == Common::INVALID_GAME_OBJECT_ID64 ) )
    m_targetId = owner->summon().actorId();

  // NPC ground casts snapshot their chosen victim's position at cast start.
  if( !m_castOrigin && ( !m_actionData->data().SelectGround || m_pSource->isBattleNpc() ) && m_targetId && !hasClientsideTarget() )
  {
    if( auto pTarget = m_pSource->lookupTargetById( m_targetId, m_canTargetDead ) )
    {
      m_pos = pTarget->getPos();
      // Dragonfire Dive hits a circle, but its landing point follows the selected enemy.
      if( m_castType == CastType::SingleTarget || ( m_category == ActionCategory::LimitBreak && m_range ) ||
          ( m_pSource->isPlayer() && ( getId() == Dragoon::Dragonfire || getId() == 174 || getId() == 3585 ) ) )
        m_pTarget = pTarget->getAsChara();
    }
  }

  m_lutEntry = {};
  // A roaming enemy and a scripted encounter can use different versions of the same skill.
  // Catalogue actions can share IDs with player jobs. Their effects replace the job script.
  m_enemySkill = enemySkill && m_pSource->isBattleNpc();
  if( m_enemySkill )
    m_lutEntry = *enemySkill;
  else if( ActionLut::validEntryExists( static_cast< uint16_t >( getId() ) ) )
    m_lutEntry = ActionLut::getEntry( static_cast< uint16_t >( getId() ) );
  else
    m_lutEntry.aggroModifier = 1.f;

  if( m_pSource->isPlayer() )
  {
    applyActionTraits( *m_pSource, getId(), m_lutEntry, m_recastTimeMs );
    updateJobTiming( *m_pSource, getId(), m_category, m_actionData->data().CastTime * 100,
                     m_actionData->data().RecastTime * 100, m_castTimeMs, m_recastTimeMs );
    if( isAbility() )
      if( auto spear = m_pSource->getStatusEffectById( 832 ) )
        m_recastTimeMs = m_recastTimeMs * ( 100 - spear->getParam() ) / 100;
    if( getId() == 2870 && traitLevel( *m_pSource, ClassJob::Machinist ) >= 36 )
      m_range = m_effectRange = 12;
    if( getId() == 3627 && m_pSource->hasStatusEffect( DarkKnight::Arts ) && isCorrectCombo() )
      m_lutEntry.aggroModifier *= 2.f;
    if( getId() == 3616 ) m_canTargetHostile = true;
    if( getId() == 106 && traitLevel( *m_pSource, ClassJob::Archer ) >= 36 )
      m_range = m_effectRange = 12;
    if( getId() == 145 && traitLevel( *m_pSource, ClassJob::Thaumaturge ) >= 36 )
    {
      m_castType = CastType::Circle;
      m_effectRange = 5;
      m_lutEntry.targetFilter = Common::TargetFilter::Enemies;
    }
    if( ( getId() == 131 || getId() == 162 || getId() == 2266 || getId() == 3615 || getId() == 2890 || getId() == 2871 ||
          Astrologian::card( getId() ) ) && m_targetId )
      if( auto target = m_pSource->lookupTargetById( m_targetId ) )
        m_pTarget = target->getAsChara();
    if( getId() == 3573 || getId() == 2270 ) m_pos = m_pSource->getPos();
    if( isWeaponskill() && m_pSource->hasStatusEffect( TheWanderersMinuetStatus ) &&
        ( m_actionData->data().UseClassJob == static_cast< uint8_t >( ClassJob::Archer ) ||
          m_actionData->data().UseClassJob == static_cast< uint8_t >( ClassJob::Bard ) ) )
      m_castTimeMs = getId() == 98 && m_pSource->hasStatusEffect( StraightShotReady ) ? 0 :
                     Math::CalcStats::actionTimeMs( *m_pSource, m_category, 1500 );
    if( BlackMagic::freeCast( *m_pSource, getId() ) )
      m_castTimeMs = 0;
    else if( ( ( getId() == 147 || getId() == 152 || getId() == 162 ) && m_pSource->hasStatusEffect( UmbralIceIIIStatus ) ) ||
             ( ( getId() == 146 || getId() == 154 || getId() == 159 ) && m_pSource->hasStatusEffect( AstralFireIIIStatus ) ) )
      m_castTimeMs /= 2;
  }

  if( !m_enemySkill && m_pSource->isBattleNpc() && m_pSource->getTerritoryTypeId() == 166 )
  {
    // The Manor bosses use the same ailments as the roaming enemies, with their own damage.
    if( ( getId() == 513 || getId() == 705 ) && m_lutEntry.statuses.target.empty() )
    {
      const bool mist = getId() == 705;
      auto& status = m_lutEntry.statuses.target.emplace_back();
      status.id = mist ? 66 : 17;
      status.duration = mist ? 3000 : 9000;
      status.statusRefreshPolicy = 1;
      status.flag = static_cast< uint32_t >( StatusEffectFlag::DebuffCategory ) |
                    static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath );
      if( mist )
      {
        status.flag |= static_cast< uint32_t >( StatusEffectFlag::LockActions ) |
                       static_cast< uint32_t >( StatusEffectFlag::LockControl ) |
                       static_cast< uint32_t >( StatusEffectFlag::LockMovement );
        m_lutEntry.potency = fallbackPotency;
      }
      else
        status.flag |= static_cast< uint32_t >( StatusEffectFlag::CanDispel );
    }
    if( getId() == 860 )
      m_lutEntry.drain = true;
  }

  if( m_pSource->isBattleNpc() && m_pSource->getTerritoryTypeId() == 171 &&
      ( getId() == 512 || getId() == 513 ) && m_lutEntry.statuses.target.empty() )
  {
    auto& gaze = m_lutEntry.statuses.target.emplace_back();
    gaze.id = getId() == 512 ? 5 : 17; // Amnesia and Paralysis
    gaze.duration = 9000;
    gaze.statusRefreshPolicy = 1;
    gaze.flag = static_cast< uint32_t >( StatusEffectFlag::DebuffCategory ) |
                static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath ) |
                static_cast< uint32_t >( StatusEffectFlag::CanDispel );
  }

  // Self-centred area effects can debuff enemies without selecting one or dealing damage.
  if( m_pSource->isBattleNpc() && m_castType != CastType::SingleTarget && !m_canTargetHostile )
  {
    const auto& statuses = m_lutEntry.statuses.target;
    m_canTargetHostile = std::any_of( statuses.begin(), statuses.end(), []( const auto& status ) {
      return ( status.flag & static_cast< uint32_t >( StatusEffectFlag::DebuffCategory ) ) != 0;
    } );
  }

  if( fallbackPotency && !m_lutEntry.isValid() )
    m_lutEntry.potency = fallbackPotency;

  if( m_pSource->isBattleNpc() && m_pSource->getTerritoryTypeId() == 361 )
  {
    auto debuff = [&]( uint16_t id, unsigned duration, int tick ) {
      auto& status = m_lutEntry.statuses.target.emplace_back();
      status.id = id;
      status.duration = status.maxDuration = duration;
      status.statusRefreshPolicy = 1;
      status.flag = static_cast< uint32_t >( StatusEffectFlag::DebuffCategory ) |
                    static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath ) |
                    static_cast< uint32_t >( StatusEffectFlag::CanDispel );
      if( tick )
        status.modifiers.push_back( { Common::ParamModifier::TickDamage, tick } );
    };
    switch( getId() )
    {
      case 2482: m_lutEntry.selfDestruct = true; break; // Final Sting
      case 2208: // Streak uses the distance to the chosen player for its line.
        m_castType = CastType::Box;
        m_effectRange = static_cast< uint8_t >( std::min( 100.f, Common::Util::distance( m_pSource->getPos(), m_pos ) + 1.f ) );
        break;
      case 2210:
      case 2218:
        m_lutEntry.knockback = 2;
        break;
      case 2212:
      case 2213:
      case 2318: debuff( 484, 10000, 25 ); break;
      case 2234: debuff( 531, 9000, 20 ); break;
      case 2236: m_lutEntry.drawIn = true; break;
      case 588: debuff( 17, 10000, 0 ); break;
      case 389: debuff( 56, 12000, 0 ); break;
      case 1885: debuff( 18, 9000, 30 ); break;
    }
  }

  if( m_pSource->isBattleNpc() && m_pSource->getTerritoryTypeId() == 367 )
  {
    if( getId() == 2893 )
    {
      m_lutEntry.potency = 0;
      auto& power = m_lutEntry.statuses.caster.emplace_back();
      power.id = 53;
      power.duration = power.maxDuration = 6000;
      power.flag = static_cast< uint32_t >( StatusEffectFlag::BuffCategory ) |
                   static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath );
      power.modifiers.push_back( { Common::ParamModifier::DamageDealtPercent, 15 } );
    }
    else if( ( getId() == 410 || getId() == 3255 || getId() == 3256 ) && m_lutEntry.statuses.target.empty() )
    {
      auto& status = m_lutEntry.statuses.target.emplace_back();
      status.id = getId() == 410 ? 1 : 18;
      status.duration = status.maxDuration = getId() == 410 ? 9000 : 15000;
      status.statusRefreshPolicy = 1;
      status.flag = static_cast< uint32_t >( StatusEffectFlag::DebuffCategory ) |
                    static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath ) |
                    static_cast< uint32_t >( StatusEffectFlag::CanDispel );
      if( getId() == 410 )
        status.flag |= static_cast< uint32_t >( StatusEffectFlag::LockMovement ) |
                       static_cast< uint32_t >( StatusEffectFlag::LockActions );
      else
        status.modifiers.push_back( { Common::ParamModifier::TickDamage, 30 } );
    }
  }

  // Stranger Tides is a type-zero announcement. The spout owns World's End.
  if( getId() == 3266 && m_pSource->isBattleNpc() && m_pSource->getTerritoryTypeId() == 387 )
    m_castType = CastType::SingleTarget;

  if( m_pSource->isBattleNpc() && m_pSource->getTerritoryTypeId() == 371 )
  {
    // Frost Bombs share 872 with Wandil but hit for about a quarter
    // of his damage (median 175 vs 719 in archived pulls).
    if( getId() == 872 && m_pSource->getAsBNpc()->getBNpcBaseId() == 3337 )
      m_lutEntry.potency = 25;
    // Cold Wave and Howling Moon are self announcements with effect type zero.
    // The corresponding helper actors own the ground and line hits.
    if( getId() == 3083 || getId() == 3235 )
      m_castType = CastType::SingleTarget;
    if( getId() == 3085 || getId() == 3156 || getId() == 3257 )
      m_lutEntry.selfDestruct = true;
    if( getId() == 3087 || getId() == 3089 || getId() == 3103 )
    {
      auto& status = m_lutEntry.statuses.target.emplace_back();
      const bool freeze = getId() != 3089;
      status.id = freeze ? 487 : 202;
      status.duration = status.maxDuration = freeze ? 9000 : 20000;
      status.statusRefreshPolicy = 1;
      status.flag = static_cast< uint32_t >( StatusEffectFlag::DebuffCategory ) |
                    static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath );
      if( freeze )
      {
        status.flag |= static_cast< uint32_t >( StatusEffectFlag::LockMovement ) |
                       static_cast< uint32_t >( StatusEffectFlag::LockActions );
        status.modifiers.push_back( { Common::ParamModifier::TickDamage, 100 } );
      }
      else
        status.modifiers.push_back( { Common::ParamModifier::DamageTakenPercent, 20 } );
    }
  }
  if( m_pSource->isBattleNpc() && ( m_pSource->getTerritoryTypeId() == 365 ||
      ( m_pSource->getTerritoryTypeId() == 371 && getId() == 2224 ) ) )
  {
    if( getId() == 2314 )
    {
      m_castType = CastType::Box;
      m_effectRange = static_cast< uint8_t >( std::min( 100.f, Common::Util::distance( m_pSource->getPos(), m_pos ) + 1.f ) );
    }
    if( getId() >= 2310 && getId() <= 2314 && m_lutEntry.statuses.target.empty() )
    {
      auto& infirmity = m_lutEntry.statuses.target.emplace_back();
      infirmity.id = 172;
      infirmity.duration = infirmity.maxDuration = 15000;
      infirmity.statusRefreshPolicy = 1;
      infirmity.flag = static_cast< uint32_t >( StatusEffectFlag::DebuffCategory ) |
                       static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath );
      infirmity.modifiers.push_back( { Common::ParamModifier::HealingMagicRecoveryPercent, -25 } );
    }
    if( getId() == 2224 || getId() == 2315 )
    {
      auto& power = m_lutEntry.statuses.caster.emplace_back();
      power.id = 443;
      power.duration = power.maxDuration = 20000;
      power.flag = static_cast< uint32_t >( StatusEffectFlag::BuffCategory ) |
                   static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath );
      power.modifiers.push_back( { Common::ParamModifier::DamageDealtPercent, 20 } );
    }
  }
  if( m_pSource->isBattleNpc() && m_pSource->getTerritoryTypeId() == 373 )
  {
    // The Best Men's swings are about a third of a boss auto in the
    // same pulls. Sharing 872 with Avere otherwise gives them his potency.
    if( getId() == 872 && m_pSource->getAsBNpc()->getBNpcBaseId() == 3048 )
      m_lutEntry.potency = 35;
    if( getId() == 357 )
    {
      auto& power = m_lutEntry.statuses.caster.emplace_back();
      power.id = 443;
      power.duration = power.maxDuration = 15000;
      power.flag = static_cast< uint32_t >( StatusEffectFlag::BuffCategory ) |
                   static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath );
      power.modifiers.push_back( { Common::ParamModifier::DamageDealtPercent, 15 } );
    }
    const bool terror = getId() == 740 || getId() == 2407;
    const bool paralysis = getId() == 1914 || getId() == 1916;
    if( ( terror || paralysis || getId() == 701 || getId() == 1289 ) && m_lutEntry.statuses.target.empty() )
    {
      auto& effect = m_lutEntry.statuses.target.emplace_back();
      effect.id = terror ? 66 : paralysis ? 17 : 14;
      effect.duration = effect.maxDuration = terror ? 3000 : 10000;
      effect.statusRefreshPolicy = 1;
      effect.flag = static_cast< uint32_t >( StatusEffectFlag::DebuffCategory ) |
                    static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath );
      if( terror )
        effect.flag |= static_cast< uint32_t >( StatusEffectFlag::LockMovement ) |
                       static_cast< uint32_t >( StatusEffectFlag::LockActions );
      else
        effect.flag |= static_cast< uint32_t >( StatusEffectFlag::CanDispel );
    }
  }

  if( m_pSource->isBattleNpc() && m_pSource->getTerritoryTypeId() == 363 )
  {
    auto debuff = [&]( uint16_t id, unsigned duration, bool lock = false ) {
      m_canTargetHostile = true;
      auto& status = m_lutEntry.statuses.target.emplace_back();
      status.id = id;
      status.duration = status.maxDuration = duration;
      status.statusRefreshPolicy = 1;
      status.flag = static_cast< uint32_t >( StatusEffectFlag::DebuffCategory ) |
                    static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath );
      if( lock )
        status.flag |= static_cast< uint32_t >( StatusEffectFlag::LockActions ) |
                       static_cast< uint32_t >( StatusEffectFlag::LockMovement );
      else if( id != 424 && id != 430 )
        status.flag |= static_cast< uint32_t >( StatusEffectFlag::CanDispel );
      if( id == 275 || id == 18 )
        status.modifiers.push_back( { Common::ParamModifier::TickDamage, 25 } );
      if( id == 323 )
        status.modifiers.push_back( { Common::ParamModifier::HealingMagicRecoveryPercent, -25 } );
      if( id == 424 || id == 430 )
        status.modifiers.push_back( { Common::ParamModifier::DamageTakenPercent, id == 424 ? 25 : 10 } );
    };
    switch( getId() )
    {
      case 1854:
        m_lutEntry.drawIn = true;
        debuff( 149, 2000, true );
        break;
      case 941:
      case 1904: debuff( 323, 10000 ); break;
      case 1849:
      case 1898: debuff( 275, 9000 ); break;
      case 1884: debuff( 423, 4000, true ); break;
      case 1891:
      case 1289: debuff( 14, 6000 ); break;
      case 1893: debuff( 424, 60000 ); break;
      case 1897:
        m_canTargetFriendly = true;
        m_lutEntry.curePotency = 140;
        break;
      case 1909: debuff( 430, 15000 ); break;
      case 1911: debuff( 18, 9000 ); break;
      case 1914:
      case 1916: debuff( 17, 10000 ); break;
    }
  }

  if( m_pSource->isBattleNpc() && m_pSource->getTerritoryTypeId() == 360 )
  {
    if( getId() == 2076 )
    {
      m_canTargetHostile = true;
      m_lutEntry.drawIn = true;
    }
    if( getId() == 2102 || getId() == 2081 )
    {
      auto& status = m_lutEntry.statuses.target.emplace_back();
      status.id = getId() == 2102 ? 17 : 271;
      status.duration = status.maxDuration = getId() == 2102 ? 6000 : 15000;
      status.statusRefreshPolicy = 1;
      status.flag = static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath ) |
                    static_cast< uint32_t >( StatusEffectFlag::DebuffCategory ) |
                    static_cast< uint32_t >( StatusEffectFlag::CanDispel );
    }
    if( getId() == 2123 || getId() == 2124 )
    {
      m_canTargetFriendly = true;
      m_lutEntry.curePotency = getId() == 2123 ? 250 : 150;
    }
  }

  if( m_pSource->isBattleNpc() && m_pSource->getTerritoryTypeId() == 350 )
  {
    if( getId() == 1008 )
    {
      // The Hard mode sentry shields Halicarnassus instead of itself.
      m_canTargetFriendly = true;
      m_lutEntry.statuses.target.swap( m_lutEntry.statuses.caster );
    }
    else if( getId() == 1697 || getId() == 1707 || getId() == 1719 )
    {
      // Void Blizzard slows, Death Scythe inflicts Heavy and Beguiling Mist seduces.
      auto& effect = m_lutEntry.statuses.target.emplace_back();
      effect.id = getId() == 1697 ? 9 : getId() == 1707 ? 14 : 227;
      effect.duration = effect.maxDuration = getId() == 1697 ? 12000 : getId() == 1707 ? 30000 : 5000;
      effect.statusRefreshPolicy = 1;
      effect.flag = static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath ) |
                    static_cast< uint32_t >( StatusEffectFlag::DebuffCategory );
      if( getId() == 1719 )
        effect.flag |= static_cast< uint32_t >( StatusEffectFlag::LockActions ) |
                       static_cast< uint32_t >( StatusEffectFlag::LockMovement ) |
                       static_cast< uint32_t >( StatusEffectFlag::LockControl );
      else
        effect.flag |= static_cast< uint32_t >( StatusEffectFlag::CanDispel );
    }
  }

  // The relic trial also uses Ram's Breath. Only the Cutter's Cry hit
  // has a confirmed 30-second Heavy.
  if( getId() == 1102 && m_pSource->isBattleNpc() && m_pSource->getTerritoryTypeId() == 170 &&
      m_lutEntry.statuses.target.empty() )
  {
    auto& heavy = m_lutEntry.statuses.target.emplace_back();
    heavy.id = 14;
    heavy.duration = heavy.maxDuration = 30000;
    heavy.statusRefreshPolicy = 1;
    heavy.flag = static_cast< uint32_t >( StatusEffectFlag::DebuffCategory ) |
                 static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath ) |
                 static_cast< uint32_t >( StatusEffectFlag::CanDispel );
  }

  // Only apply the stun to actual hits by the observed variants of these shared actions.
  if( m_pSource->isBattleNpc() && m_lutEntry.statuses.target.empty() &&
      ( ( getId() == 659 && m_pSource->getAsBNpc()->getLayoutId() == 4246177 ) ||
        ( getId() == 935 && m_pSource->getTerritoryTypeId() == 163 && m_pSource->getAsBNpc()->getBNpcBaseId() == 1767 ) ) )
  {
    auto& stun = m_lutEntry.statuses.target.emplace_back();
    stun.id = 2;
    stun.duration = 3000;
    stun.statusRefreshPolicy = 1;
    stun.flag = static_cast< uint32_t >( StatusEffectFlag::DebuffCategory ) |
                static_cast< uint32_t >( StatusEffectFlag::LockActions ) |
                static_cast< uint32_t >( StatusEffectFlag::LockControl ) |
                static_cast< uint32_t >( StatusEffectFlag::LockMovement ) |
                static_cast< uint32_t >( StatusEffectFlag::RemoveOnDeath );
    stun.requiresHit = true;
  }

  m_actionResultBuilder = make_ActionResultBuilder( m_pSource, getId(), m_lutEntry.aggroModifier, m_resultId, m_requestId );
  if( m_castOrigin )
  {
    m_actionResultBuilder->setCastActorId( getCastActorId() );
    if( m_castActorId && m_targetId == m_castActorId )
      m_actionResultBuilder->setMainTarget( m_castActorId );
    m_actionResultBuilder->setCastPosition( m_pos, Common::Util::floatToUInt16Rot( m_rot ) );
  }
  else if( m_pSource->isBattleNpc() && m_castType != CastType::SingleTarget )
  {
    // Keep the cast origin and heading through the hit, even if enmity changes mid-cast.
    m_rot = m_pSource->getRot();
    const bool directional = isDirectional( m_castType );
    const auto offset = m_pos - m_pSource->getPos();
    if( directional && std::hypot( offset.x, offset.z ) > 0.001f )
      m_rot = std::atan2( offset.x, offset.z );
    // Tail Drive is aimed behind the dragon. Keep its threat target in front.
    if( isTailDrive( *m_pSource, getId() ) )
      m_rot = std::atan2( -std::sin( m_rot ), -std::cos( m_rot ) );
    // Landslide uses the chosen player only to aim. The omen and effect
    // both begin under Titan, even if the player moves during the cast.
    if( getId() == 650 )
    {
      m_targetId = m_pSource->getId();
      m_pos = m_pSource->getPos();
    }
    m_actionResultBuilder->setCastPosition( m_pos, Common::Util::floatToUInt16Rot( m_rot ) );
    // The first actor hit may be off-axis. Never turn a cleave toward that actor.
    if( directional || m_targetId == m_pSource->getId() )
      m_actionResultBuilder->setMainTarget( m_pSource->getId() );
  }
  if( m_category == ActionCategory::LimitBreak && m_pSource->isPlayer() && m_range )
  {
    m_lutEntry.targetFilter = Common::TargetFilter::Enemies;
    m_canTargetHostile = true;
    if( m_actionData->data().SelectGround )
      m_actionResultBuilder->setCastPosition( m_pos, Common::Util::floatToUInt16Rot( m_rot ) );
  }
  addDefaultActorFilters();

  return true;
}

void Action::Action::setPos( const Common::Vector3& pos )
{
  m_pos = pos;
}

const Common::Vector3& Action::Action::getPos() const
{
  return m_pos;
}

void Action::Action::setRot( float rot )
{
  m_rot = rot;
}

float Action::Action::getRot() const
{
  return m_rot;
}

void Action::Action::setTargetId( uint64_t targetId )
{
  m_targetId = targetId;
}

uint64_t Action::Action::getTargetId() const
{
  return m_targetId;
}

bool Action::Action::hasClientsideTarget() const
{
  return m_targetId > 0xFFFFFFFF;
}

bool Action::Action::isInterrupted() const
{
  return m_interruptType != Common::ActionInterruptType::None;
}

int Action::Action::getInterruptTickCount() const
{
  return m_interruptTickCount;
}

void Action::Action::addInterruptTickCount()
{
  m_interruptTickCount++;
}

Common::ActionInterruptType Action::Action::getInterruptType() const
{
  return m_interruptType;
}

void Action::Action::setInterrupted( Common::ActionInterruptType type )
{
  if( type == Common::ActionInterruptType::DamageInterrupt && m_surecast )
    return;
  m_interruptType = type;
}

// Evaluate after a queued spell is released, before deciding whether it needs a cast slot.
void Action::Action::prepareSpellCast()
{
  // A queued action can gain or lose its instant cast before release.
  if( m_pSource->isPlayer() && ( getId() == 152 || BlackMagic::thunder( getId() ) ) )
  {
    m_castTimeMs = BlackMagic::freeCast( *m_pSource, getId() ) ? 0 :
      Math::CalcStats::actionTimeMs( *m_pSource, m_category, m_actionData->data().CastTime * 100 );
    if( getId() == 152 && m_pSource->hasStatusEffect( UmbralIceIIIStatus ) )
      m_castTimeMs /= 2;
  }
  if( m_pSource->isPlayer() && isWeaponskill() &&
      ( m_actionData->data().UseClassJob == static_cast< uint8_t >( ClassJob::Archer ) ||
        m_actionData->data().UseClassJob == static_cast< uint8_t >( ClassJob::Bard ) ) )
    m_castTimeMs = m_pSource->hasStatusEffect( TheWanderersMinuetStatus ) &&
                   !( getId() == 98 && m_pSource->hasStatusEffect( StraightShotReady ) ) ?
                   Math::CalcStats::actionTimeMs( *m_pSource, m_category, 1500 ) : 0;
  updateJobTiming( *m_pSource, getId(), m_category, m_actionData->data().CastTime * 100,
                   m_actionData->data().RecastTime * 100, m_castTimeMs, m_recastTimeMs );
  if( !m_pSource->isPlayer() || !isSpell() || !m_castTimeMs )
    return;
  m_swiftcast = m_pSource->hasStatusEffect( 167 );
  m_surecast = !m_swiftcast && m_pSource->hasStatusEffect( 160 );
  if( m_swiftcast )
    setCastTime( 0 );
}

uint32_t Action::Action::getCastTime() const
{
  return m_castTimeMs;
}

uint32_t Action::Action::getDisplayedCastTime() const
{
  // NPC results arrive about 300 ms after the advertised bar ends. Keep the
  // server deadline and explicit script overrides in full milliseconds.
  return m_pSource->isBattleNpc() && m_castTimeMs > 300 ? m_castTimeMs - 300 : m_castTimeMs;
}

void Action::Action::setCastTime( uint32_t castTime )
{
  m_castTimeMs = castTime;
}

bool Action::Action::hasCastTime() const
{
  return m_castTimeMs > 0;
}

bool Action::Action::isAbility() const
{
  return m_category == ActionCategory::Ability;
}

bool Action::Action::isWeaponskill() const
{
  return m_category == ActionCategory::Weaponskill;
}

bool Action::Action::isSpell() const
{
  return m_category == ActionCategory::Spell;
}

uint32_t Action::Action::getCastActorId() const
{
  return m_castActorId ? m_castActorId : m_pSource->getId();
}

Entity::CharaPtr Action::Action::getSourceChara() const
{
  return m_pSource;
}

Entity::CharaPtr Action::Action::getTargetChara() const
{
  return m_pTarget;
}

bool Action::Action::update()
{
  // action has not been started yet
  if( m_startTime == 0 )
    return false;

  if( isInterrupted() )
  {
    interrupt();
    return true;
  }

  auto tickCount = static_cast< time_t >( Common::Util::getTimeMs() );
  auto startTime = static_cast< time_t >( m_startTime );
  uint64_t castTime = m_castTimeMs;

  if( auto player = m_pSource->getAsPlayer() )
  {
    auto lastActionTick = static_cast< time_t >( player->getLastActionTick() );
    uint32_t lastTickMs = 0;
    if( lastActionTick > 0 )
    {
      lastTickMs = static_cast< uint32_t >( std::difftime( tickCount, lastActionTick ) );
      if( lastTickMs > 100 ) //max 100ms
        lastTickMs = 100;
    }

    player->setLastActionTick( tickCount );
    uint64_t delayMs = 100ull - lastTickMs;
    castTime = ( m_castTimeMs + delayMs );
  }

  const auto elapsed = tickCount > startTime ? static_cast< uint64_t >( tickCount - startTime ) : 0;
  m_castTimeRestMs = elapsed < m_castTimeMs ? m_castTimeMs - elapsed : 0;

  // NPC hostile AoEs freeze their victims at the end of the telegraph, then
  // revalidate those actors at the real results deadline.
  if( !m_frozenTargets && elapsed >= getDisplayedCastTime() && elapsed <= m_castTimeMs &&
      getDisplayedCastTime() < m_castTimeMs && isAreaAttack() )
  {
    if( auto npc = m_pSource->getAsBNpc(); npc && !npc->getBuddyOwner() )
    {
      std::vector< Entity::CharaPtr > victims;
      snapshotAffectedActors( victims );
      auto& frozen = m_frozenTargets.emplace();
      frozen.reserve( victims.size() );
      for( const auto& victim : victims )
        frozen.push_back( { victim, victim->getDeathCount() } );
    }
  }

  if( !hasCastTime() || std::difftime( tickCount, startTime ) > castTime )
  {
    execute();
    return true;
  }

  if( !m_pTarget && m_targetId && !hasClientsideTarget() && !m_castOrigin )
  {
    if( auto pTarget = m_pSource->lookupTargetById( m_targetId, m_canTargetDead ) )
      m_pTarget = pTarget->getAsChara();
  }

  if( !checkCast() )
  {
    setInterrupted( Common::ActionInterruptType::RegularInterrupt );
    interrupt();
    return true;
  }

  return false;
}

static InstanceContentPtr limitBreakDuty( const Entity::Chara& caster )
{
  auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( caster.getTerritoryId() );
  return zone ? zone->getAsInstanceContent() : nullptr;
}

bool Action::Action::canLimitBreak() const
{
  auto player = m_pSource->getAsPlayer();
  if( !player || !player->isAlive() )
    return false;
  auto duty = limitBreakDuty( *player );
  auto gauge = duty ? duty->getLimitBreak( *player ) : nullptr;
  if( !gauge || duty->getState() != DutyInProgress || !gauge->level() )
    return false;

  // A tick can fill another bar during a cast. Keep the tier accepted at start.
  const auto tier = m_limitTier ? m_limitTier : gauge->level();
  if( gauge->caster && ( gauge->caster != player->getId() || gauge->result != m_resultId ) )
    return false;
  auto job = Common::Service< Data::ExdData >::ref().getRow< Excel::ClassJob >( static_cast< uint8_t >( player->getClass() ) );
  if( !job || tier > 3 || job->data().LimitBreakAction[ tier - 1 ] != getId() )
    return false;
  if( m_actionData->data().SelectGround )
    return std::isfinite( m_pos.x ) && std::isfinite( m_pos.y ) && std::isfinite( m_pos.z ) &&
           Common::Util::distance( player->getPos(), m_pos ) <= m_range + player->getRadius();
  if( !m_range )
    return m_targetId == player->getId();
  return m_pTarget && m_pTarget->isBattleNpc() && player->isHostile( *m_pTarget ) &&
         !m_pTarget->getAsBNpc()->hasFlag( Entity::Untargetable ) &&
         Common::Util::distance( player->getPos(), m_pTarget->getPos() ) <= m_range + player->getRadius() + m_pTarget->getRadius();
}

bool Action::Action::beginLimitBreak()
{
  if( !canLimitBreak() )
    return false;
  auto player = m_pSource->getAsPlayer();
  auto duty = limitBreakDuty( *player );
  auto gauge = duty->getLimitBreak( *player );
  if( !gauge->reserve( player->getId(), m_resultId ) )
    return false;
  m_limitTier = static_cast< uint8_t >( gauge->level() );
  duty->sendLimitBreakCast( *gauge, player->getId(), getId(), true );
  return true;
}

bool Action::Action::endLimitBreak( bool spend )
{
  auto player = m_pSource->getAsPlayer();
  auto duty = limitBreakDuty( *player );
  auto gauge = duty ? duty->getLimitBreak( *player ) : nullptr;
  if( !gauge || !gauge->release( player->getId(), m_resultId, spend ) )
    return false;
  if( spend )
    duty->syncLimitBreak( *gauge );
  duty->sendLimitBreakCast( *gauge, player->getId(), getId(), false );
  return true;
}

void Action::Action::buildLimitBreakResults()
{
  auto duty = limitBreakDuty( *m_pSource );
  auto gauge = duty->getLimitBreak( *m_pSource->getAsPlayer() );
  const auto role = m_pSource->getRole();
  const auto index = m_limitTier - 1;
  if( role == Role::Healer || role == Role::Tank )
  {
    for( const auto& actor : m_pSource->getActionTargets( true, true ) )
    {
      auto target = actor->getAsChara();
      if( !target || !target->isPlayer() || !gauge->members.count( target->getId() ) ||
          target->getBoundEncounterId() != m_pSource->getBoundEncounterId() ||
          Common::Util::distance( m_pSource->getPos(), target->getPos() ) > m_effectRange )
        continue;
      if( !target->isAlive() && ( role != Role::Healer || m_limitTier != 3 ||
                                  !Resurrection::limitRaise( *target->getAsPlayer() ) ) )
        continue;
      m_hitActors.push_back( target );
      if( role == Role::Tank )
      {
        static constexpr int mitigation[] = { -20, -40, -80 };
        static constexpr uint32_t duration[] = { 10000, 15000, 8000 };
        const uint16_t status = getId() == 4240 ? 863 : getId() == 4241 ? 864 : 194 + index;
        m_actionResultBuilder->applyStatusEffect( target, status, duration[ index ], 0,
            { { ParamModifier::DamageTakenPercent, mitigation[ index ] } }, 0, false, true );
      }
      else
      {
        static constexpr uint32_t percent[] = { 25, 60, 100 };
        m_actionResultBuilder->heal( target, target, target->getMaxHp() * percent[ index ] / 100, TypeRecoverHp );
        if( m_limitTier == 3 )
          m_actionResultBuilder->restoreMP( target, target, target->getMaxMp() );
      }
    }
  }
  else
  {
    // Estimate base damage from the level-synced Braver and Skyshard hits.
    // Use party weapon damage, independent of the caster's buffs and crits.
    float weapons = 0.f;
    unsigned count = 0;
    for( auto id : gauge->members )
    {
      const auto& players = duty->getPlayers();
      auto player = players.count( id ) ? players.at( id ) : OfflineParty::find( id );
      if( player && player->getEquippedWeapon() )
      {
        weapons += std::max( player->getPhysicalWeaponDamage(), player->getMagicalWeaponDamage() );
        ++count;
      }
    }
    const float level = m_pSource->getAsPlayer()->getEffectiveLevel();
    const float average = count ? weapons / count : level;
    const auto base = 1.6f * level * std::clamp( average, 1.f, 2.f * level );
    static constexpr float melee[] = { 1.f, 2.2f, 3.5f };
    static constexpr float line[] = { 0.54f, 1.17f, 1.89f };
    static constexpr float magic[] = { 0.60f, 1.30f, 2.10f };
    const auto scale = role == Role::Melee ? melee[ index ] : role == Role::RangedPhysical ? line[ index ] : magic[ index ];
    snapshotAffectedActors( m_hitActors );
    for( auto& target : m_hitActors )
      m_actionResultBuilder->damage( m_pSource, target, static_cast< uint32_t >( base * scale ) );
  }
  m_actionResultBuilder->sendActionResults( m_hitActors );
}

void Action::Action::start()
{
  assert( m_pSource );
  m_frozenTargets.reset();
  if( m_category == ActionCategory::LimitBreak && !beginLimitBreak() )
  {
    interrupt();
    return;
  }
  m_startTime = Common::Util::getTimeMs();
  m_castTimeRestMs = m_castTimeMs;

  auto player = m_pSource->getAsPlayer();
  if( player )
  {
    if( getId() != 3613 && player->hasStatusEffect( Astrologian::Wheel ) )
      player->removeSingleStatusEffectById( Astrologian::Wheel );
    // EXD groups are one-based. Group zero has no recast slot.
    if( getId() == 143 && traitLevel( *player, ClassJob::Thaumaturge ) >= 16 &&
        Common::Service< Common::Random::RNGMgr >::ref().getRandGenerator< int >( 1, 100 ).next() <= 15 )
      m_recastTimeMs = 0;
    if( m_cooldownGroup && m_recastTimeMs )
      player->setRecastGroup( m_cooldownGroup - 1, static_cast< float >( m_recastTimeMs ) / 1000.f );

    Network::Util::Packet::sendActorControlSelf( *player, player->getId(), ActorControlType::ActionStart,
                                                 getActionKind(), getActionKey(), m_recastTimeMs / 10 );
  }

  if( hasCastTime() )
  {
    if( !m_castOrigin && isDirectional( m_castType ) )
    {
      if( auto npc = m_pSource->getAsBNpc() )
      {
        if( getId() == 650 && npc->getAgentId() != -1 && npc->getNaviIsPathing() )
        {
          auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( npc->getTerritoryId() );
          if( zone && zone->getNaviProvider() )
          {
            zone->getNaviProvider()->resetMoveTarget( npc->getAgentId() );
            npc->setNaviIsPathing( false );
          }
        }
        if( !isTailDrive( *npc, getId() ) )
          npc->setRot( m_rot );
        npc->sendPositionUpdate( m_startTime );
      }
    }
    auto castPacket = std::make_shared< ActorCastPacket >( *this );
    server().queueForPlayers( m_pSource->getInRangePlayerIds( m_pSource->isPlayer() ), castPacket );

    if( player )
      player->setCondition( PlayerCondition::Casting );
  }

  onStart();

  // instantly finish cast if there's no cast time
  if( !hasCastTime() && !isInterrupted() )
    execute();
}

static void dividePudding( const Entity::BNpcPtr& caster )
{
  if( !caster || caster->getBNpcBaseId() != 2318 || !caster->isAlive() )
    return;
  auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( caster->getTerritoryId() );
  auto instance = zone ? zone->getAsInstanceContent() : nullptr;
  auto target = caster->hateListGetHighest();
  if( !instance || instance->getInstanceContentId() != 17 || instance->getState() != InstanceContentState::DutyInProgress ||
      !target || !target->isAlive() || !caster->canResolveAction( *target ) )
    return;

  // Repeated casts can leave several fragments alive. Never borrow another
  // pudding's slots or replace a dying actor before the territory removes it.
  for( uint32_t slot = 0; slot < 3; ++slot )
  {
    const auto layout = 0x80000000u | ( slot << 24 ) | caster->getLayoutId();
    if( zone->getActiveBNpcByLayoutId( layout ) )
      continue;
    Encounter::EncounterBNpc split{};
    split.layoutId = 4490989;
    split.type = Common::BNpcType::Enemy;
    if( auto add = zone->createEncounterBNpc( split, layout, caster->getLevel(), caster->getPos() ) )
    {
      zone->pushActor( add );
      add->aggro( target );
    }
    break;
  }
}

// These actions announce a mechanic. The encounter controls the
// subsequent add, dash or area attack, so the announcement has no potency.
static bool isEncounterAnnouncement( const Entity::Chara& source, uint32_t action )
{
  if( !source.isBattleNpc() )
    return false;
  return ( action == 778 && source.getFateId() >= 196 && source.getFateId() <= 207 ) ||
         ( source.getTerritoryTypeId() == 371 &&
           ( action == 3080 || action == 3082 || action == 3083 || action == 3101 || action == 3235 ) ) ||
         ( source.getTerritoryTypeId() == 365 &&
           ( action == 2300 || action == 2316 ) ) ||
         ( source.getTerritoryTypeId() == 373 &&
           ( action == 2401 || action == 2646 ) ) ||
         ( source.getTerritoryTypeId() == 361 &&
           ( action == 2204 || action == 2215 || action == 2229 || action == 2231 || action == 2232 || action == 2477 ) ) ||
         ( source.getTerritoryTypeId() == 363 &&
           ( action == 1845 || action == 1846 || action == 1850 || action == 1892 || action == 1901 || action == 1915 ) ) ||
         ( source.getTerritoryTypeId() == 360 &&
           ( action == 2074 || action == 2099 || action == 2103 || action == 2125 || action == 2127 ) ) ||
         ( ( action == 565 || action == 1019 ) && source.getTerritoryTypeId() == 168 ) ||
         // Graffias creates the pod and pool in the dungeon update. Tail Molt exposes the part.
         ( source.getTerritoryTypeId() == 169 && ( action == 698 || action == 702 || action == 704 ) ) ||
         ( source.getTerritoryTypeId() == 172 && ( action == 630 || action == 1040 || action == 1081 ) ) ||
         ( source.getTerritoryTypeId() == 160 &&
           ( action == 1493 || action == 1495 || action == 1501 || action == 1545 || action == 1666 ) ) ||
         ( action == 949 && source.getTerritoryTypeId() == 159 ) ||
         ( action == 1151 && source.getTerritoryTypeId() == 217 ) ||
         ( action == 1436 && source.getTerritoryTypeId() == 224 ) ||
         ( action == 644 && source.getTerritoryTypeId() == 206 ) ||
         ( source.getTerritoryTypeId() == 170 && ( action == 1107 || action == 1110 ) ) ||
         action == 645 || action == 653 || action == 654 || action == 655 || action == 1477 ||
         ( source.getTerritoryTypeId() == 441 && ( action == 3805 || action == 3814 || action == 3815 || action == 5013 ) );
}

void Action::Action::onStart()
{
  if( m_pSource->isPlayer() && ( Machinist::special( getId() ) || Astrologian::deck( getId() ) || getId() == 3611 ) )
    return;
  if( m_pSource->isPlayer() && ( Ninja::sign( getId() ) || getId() == 2262 || getId() == 2272 ||
                                getId() == 3546 || getId() == 4262 ) )
    return;
  if( m_limitTier || isEncounterAnnouncement( *m_pSource, getId() ) ||
      ( m_pSource->isPlayer() && ( getId() == Dragoon::ElusiveJump || getId() == 140 ||
                                   getId() == 174 || getId() == 3585 || getId() == 165 || getId() == 170 ||
                                   getId() == 180 || getId() == 184 || getId() == 155 ) ) )
    return;
  auto& scriptMgr = Common::Service< Scripting::ScriptMgr >::ref();
  auto player = m_pSource->getAsPlayer();

  // check the lut too and see if we have something usable, otherwise cancel the cast
  if( !m_enemySkill && !scriptMgr.onStart( *this ) && !m_lutEntry.isValid() )
  {
    // script not implemented and insufficient lut data (no potencies)
    interrupt();

    if( player )
    {
      Manager::PlayerMgr::sendUrgent( *player, "Action not implemented, missing script/lut entry for action#{0}", getId() );
      player->setCurrentAction( nullptr );
    }

    return;
  }

}

void Action::Action::interrupt()
{
  assert( m_pSource );
  m_frozenTargets.reset();
  if( m_limitTier )
    endLimitBreak( false );
  if( m_interruptType == ActionInterruptType::None )
    m_interruptType = ActionInterruptType::RegularInterrupt;
  // things that aren't players don't care about cooldowns and state flags
  if( m_pSource->isPlayer() )
  {
    auto pPlayer = m_pSource->getAsPlayer();

    // todo: reset cooldown for actual player

    // reset state flag
    //player->unsetStateFlag( PlayerStateFlag::Occupied1 );
    pPlayer->setLastActionTick( 0 );
    pPlayer->removeCondition( PlayerCondition::Casting );
  }

  if( hasCastTime() && ( !m_castOrigin || m_castActorId ) )
  {
    sendCastInterrupt();
  }

  onInterrupt();
  addInterruptTickCount();
}

void Action::Action::sendCastInterrupt() const
{
  enum Message : uint32_t
  {
    CancelAction = 537,
    CancelSpell = 538,
    InterruptAction = 540,
    InterruptSpell = 541
  };

  const bool hit = m_interruptType == ActionInterruptType::DamageInterrupt;
  const auto message = hit ? ( isSpell() ? InterruptSpell : InterruptAction )
                           : ( isSpell() ? CancelSpell : CancelAction );
  Network::Util::Packet::sendActorControl( m_pSource->getInRangePlayerIds( m_pSource->isPlayer() ), getCastActorId(),
                                           ActorControlType::CastInterrupt, message, getActionKind(), getActionKey(), hit );
}

void Action::Action::onInterrupt()
{
  auto& scriptMgr = Common::Service< Scripting::ScriptMgr >::ref();
  if( !m_enemySkill )
    scriptMgr.onInterrupt( *this );
}

void Action::Action::execute()
{
  assert( m_pSource );

  // A script may still hold a cast after a wipe or a stun has cancelled it.
  if( isInterrupted() )
    return;

  // Paralysis can interrupt a combat action before it spends resources.
  if( !m_castOrigin && m_pSource->isPlayer() && ( isSpell() || isWeaponskill() || isAbility() ) &&
      m_pSource->hasStatusEffect( 17 ) &&
      Common::Service< Common::Random::RNGMgr >::ref().getRandGenerator< int >( 1, 100 ).next() <= 20 )
  {
    interrupt();
    return;
  }

  if( !checkCast() || ( !m_castOrigin && !consumeResources() ) )
  {
    interrupt();
    return;
  }

  if( m_swiftcast )
    m_pSource->removeSingleStatusEffectById( 167 );
  if( m_surecast )
    m_pSource->removeSingleStatusEffectById( 160 );

  // Geocrush reveals the existing actor on frame zero. Register any viewers
  // who joined mid-jump before the result arrives.
  if( getId() == 651 )
    if( auto titan = m_pSource->getAsBNpc(); titan && titan->getBNpcNameId() == 1801 )
      titan->removeFlag( Entity::Invisible );

  if( hasCastTime() && m_pSource->isPlayer() )
  {
    auto pPlayer = m_pSource->getAsPlayer();
    pPlayer->setLastActionTick( 0 );
    pPlayer->removeCondition( PlayerCondition::Casting );
  }

  if( isCorrectCombo() )
  {
    if( auto player = m_pSource->getAsPlayer() )
      Manager::PlayerMgr::sendDebug( *player, "action combo success from action#{0}", player->getLastComboActionId() );
  }

  if( !hasClientsideTarget() )
    buildActionResults();
  else if( auto player = m_pSource->getAsPlayer() )
  {
    // Client-owned quest objects have no Chara to damage. Acknowledge a
    // weaponskill against its full layout handle before starting the event.
    if( getId() == 53 && ( m_targetId >> 32 ) == 1 )
    {
      auto packet = Network::Packets::WorldPackets::Server::makeEffectPacket1(
        player->getId(), static_cast< uint32_t >( m_targetId ), getId() );
      packet->data().MainTarget = packet->data().Target = m_targetId;
      packet->setRotation( player->getRotUInt16() );
      packet->setRequestId( m_requestId );
      packet->setResultId( m_resultId );
      server().queueForPlayer( player->getCharacterId(), packet );
    }
    server().playerEvents().eventObjectHit.publish( { *player, m_targetId, getId() } );
  }

  // The action slot clears on this tick. Preserve the omen heading independently
  // of hit targets, including a complete miss, without holding the parent of a subactor.
  if( !m_castOrigin && hasCastTime() && !isInterrupted() && isDirectional( m_castType ) )
    if( auto npc = m_pSource->getAsBNpc() )
      npc->finishDirectionalCast( getId() );

  // Resolve only after a completed cast has emitted its results, even if everyone dodged.
  if( m_lutEntry.selfDestruct && !isInterrupted() && m_pSource->isAlive() )
  {
    m_pSource->takeDamage( m_pSource->getHp(), false );
    return;
  }

  // A subactor has no combo or consumable status of its own.
  if( m_castOrigin )
    return;
  if( auto player = m_pSource->getAsPlayer(); player && !isInterrupted() )
    Ninja::finish( *player, getId(), isAbility() || isWeaponskill() || isSpell() );

  if( isWeaponskill() && !m_actionData->data().ComboContinue )
  {
    // potential combo starter or correct combo from last action, must hit something to progress combo
    if( !m_hitActors.empty() && ( !isComboAction() || isCorrectCombo() ) )
      m_pSource->setLastComboActionId( getId() );
    else // clear last combo action if the combo breaks
      m_pSource->setLastComboActionId( 0 );
  }

  m_pSource->removeStatusEffectByFlag( Common::StatusEffectFlag::RemoveOnActionUse );
}

std::pair< uint32_t, Common::CalcResultType > Action::Action::calcDamage( uint32_t potency, bool forceCritical )
{
  // NOTE: we truncate the float to uint32_t here (not round it), the game works the same way (supposedly)
  auto truncate = []( const std::pair< float, Common::CalcResultType >& dmg ) {
    return std::make_pair( static_cast< uint32_t >( dmg.first ), dmg.second );
  };

  const auto role = Entity::Chara::getClassJobRole( static_cast< ClassJob >( m_actionData->data().UseClassJob ) );
  const bool magical = ( isSpell() || isAbility() ) && ( role == Role::RangedMagical || role == Role::Healer );
  auto calcStat = magical ? BaseParam::Intelligence : BaseParam::Strength;
  if( !magical && m_pSource->getPrimaryStat() == BaseParam::Dexterity )
    calcStat = BaseParam::Dexterity;

  const auto wepDmg = magical ? m_pSource->getMagicalWeaponDamage() : m_pSource->getPhysicalWeaponDamage();
  if( m_category == ActionCategory::Autoattack && m_pSource->isPlayer() )
    return truncate( Math::CalcStats::calcAutoAttackDamage( *m_pSource->getAsPlayer(), calcStat, wepDmg ) );

  // Estimate potency from unblocked hits in the level 16 capture. These
  // actions use a shared LUT, including two strengths of Deepcroft miteling.
  if( auto npc = m_pSource->getAsBNpc(); npc && npc->getTerritoryTypeId() == 164 )
  {
    if( getId() == npc->getAutoAttackId() )
    {
      switch( npc->getBNpcBaseId() )
      {
        case 126: case 127: potency = 50; break;
        case 567: potency = 380; break;
        case 1349: case 1350: case 1388: potency = 235; break;
        default: potency = 150; break;
      }
    }
    else if( getId() == 966 ) // Fire
      potency = 140;
    else if( getId() == 722 ) // True Thrust
      potency = 200;
    else if( getId() == 988 ) // Drain Touch
      potency = 350;
  }

  const bool barrage = isWeaponskill() && m_castType == CastType::SingleTarget &&
                       m_pSource->isPlayer() && ( m_pSource->hasStatusEffect( BarrageStatus ) || m_pSource->hasStatusEffect( 790 ) );
  if( m_pSource->isPlayer() && Ninja::result( getId() ) && m_pSource->hasStatusEffect( Ninja::Kassatsu ) )
    forceCritical = true;
  auto damage = Math::CalcStats::calcActionDamage( *m_pSource, potency, calcStat, wepDmg, static_cast< uint8_t >( m_aspect ),
                                                   forceCritical, !barrage );
  // Ignore only Defiance's penalty for Inner Beast and Steel Cyclone.
  if( ( getId() == 49 || getId() == 51 ) && m_pSource->isPlayer() &&
      m_pSource->hasStatusEffect( Defiance ) && !m_pSource->hasStatusEffect( Unchained ) )
    damage.first /= 0.75f;
  return truncate( damage );
}

std::pair< uint32_t, Common::CalcResultType > Action::Action::calcHealing( uint32_t potency )
{
  const bool physical = getId() == 57 || getId() == 3552; // Second Wind and Equilibrium
  auto wepDmg = 1.f;

  if( auto player = m_pSource->getAsPlayer() )
  {
    auto item = player->getEquippedWeapon();
    assert( item );

    auto role = player->getRole();
    if( !physical && ( role == Common::Role::RangedMagical || role == Common::Role::Healer ) )
      wepDmg = item->getMagicalDmg();
    else
      wepDmg = item->getPhysicalDmg();
  }

  const auto heal = Math::CalcStats::calcActionHealing( *m_pSource, potency, wepDmg, physical );
  return { static_cast< uint32_t >( heal.first ), heal.second };
}

namespace
{
  // Use the ordinary same-zone position update for a player. Companions
  // also need their navigation agent moved or it walks them back next tick.
  void drawIn( Entity::Chara& caster, Entity::Chara& victim )
  {
    if( !caster.canResolveAction( victim ) || !caster.isHostile( victim ) )
      return;

    const auto origin = caster.getPos();
    const auto from = victim.getPos();
    const auto offset = from - origin;
    const auto distance = std::hypot( offset.x, offset.z );
    const auto stop = caster.getRadius() + victim.getRadius() + 0.5f;
    if( distance <= stop )
      return;
    auto landing = origin;
    landing.x += offset.x * stop / distance;
    landing.z += offset.z * stop / distance;

    auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( caster.getTerritoryId() );
    if( !zone )
      return;
    auto nav = zone->getNaviProvider();
    if( nav && !nav->visible( origin, from, victim.getId() ) )
      return;
    if( nav && nav->hasNaviMesh() )
    {
      const auto floor = nav->findNearestPosition( landing.x, landing.y, landing.z );
      // Reject a different floor or a path that would have to go around a wall.
      if( Common::Util::distance( floor, landing ) > 1.5f || !nav->hasLineOfSight( from, floor ) )
        return;
      landing = floor;
    }
    else if( std::abs( offset.y ) > 2.f )
      return;

    if( victim.isPlayer() && OfflineParty::isCompanion( victim.getId() ) )
      OfflineParty::displace( *victim.getAsPlayer(), landing );
    else
      victim.setPos( landing, false, true );
  }
}

namespace
{
  using Monoliths = std::array< Entity::BNpcPtr, HowlingEye::Pillars >;

  Monoliths getMonoliths( const Entity::BNpc& source )
  {
    Monoliths rocks{};
    auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( source.getTerritoryId() );
    auto instance = zone ? zone->getAsInstanceContent() : nullptr;
    if( !instance || instance->getInstanceContentId() != 20003 )
      return rocks;
    auto fight = instance->getEncounter( "Garuda" );
    if( !fight || ( fight->getBNpc( source.getLayoutId() ).get() != &source && !fight->isSpawnedParticipant( source ) ) )
      return rocks;
    for( size_t i = 0; i < rocks.size(); ++i )
      rocks[ i ] = fight->getBNpc( HowlingEye::FirstMonolith + i );
    return rocks;
  }

  // Only a completed Aerial Blast in normal Howling Eye overrides potency.
  unsigned resolveMonoliths( const Action::Action& action )
  {
    const auto id = action.getId();
    const auto damage = HowlingEye::pillarDamage( id );
    if( id != 662 && !damage )
      return 0;
    auto source = action.getSourceChara()->getAsBNpc();
    if( !source || source->getTerritoryTypeId() != 208 ||
        ( id == 665 ? source->getBNpcNameId() != 1647 : source->getLayoutId() != 4246177 ) )
      return 0;
    // Snapshot cover before breaking any pillar. A Song that breaks the
    // front pillar must still spare players and pillars behind it.
    auto rocks = getMonoliths( *source );
    for( auto& rock : rocks )
      if( rock && ( !rock->isAlive() || ( id != 662 && !action.coversPosition( rock->getPos() ) ) ) )
        rock.reset();
    unsigned remaining = 0;
    for( const auto& rock : rocks )
    {
      if( !rock )
        continue;
      const auto hp = rock->getHp();
      remaining += HowlingEye::sectionsRemaining( hp );
      const auto next = id == 662 || damage >= hp ? 0u : hp - damage;
      if( HowlingEye::sectionsRemaining( hp ) != HowlingEye::sectionsRemaining( next ) )
      {
        const auto viewers = rock->getInRangePlayerIds();
        // m0092 mon_sp001..003 carry the debris and sound. The separate
        // BNpcState update changes which parts stay visible after the effect.
        Network::Util::Packet::sendActorControl( viewers, rock->getId(), PlayCharacterActionTimeline, 1713 + HowlingEye::modelState( hp ) - 26 );
        Network::Util::Packet::sendActorControl( viewers, rock->getId(), SetBNpcState, HowlingEye::modelState( next ) );
      }
      rock->takeDamage( hp - next, false );
    }
    return id == 662 ? HowlingEye::blastPotency( remaining ) : 0;
  }
}

void Action::Action::buildActionResults()
{
  if( m_limitTier )
  {
    buildLimitBreakResults();
    return;
  }
  if( isEncounterAnnouncement( *m_pSource, getId() ) )
  {
    // Ensnare explicitly targets a friendly slime, bypassing damage filters.
    auto target = m_pSource->lookupTargetById( m_targetId );
    if( !target || !target->getAsChara() || !target->getAsChara()->isAlive() )
    {
      interrupt();
      return;
    }
    if( getId() == 2477 && m_pSource->getTerritoryTypeId() == 361 )
    {
      auto parent = m_pSource->getAsBNpc();
      auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( parent->getTerritoryId() );
      auto packs = zone ? zone->getEncounter( "HullbreakerPacks" ) : nullptr;
      if( packs && parent->isAlive() && parent->hateListGetHighest() )
      {
        // Hatch resolves after the four-second cast. Each Ninki Nanka owns
        // its brood, even when both parents are pulled together.
        Encounter::TimepointDataBNpcSpawner brood;
        brood.m_layoutId = 4725438;
        brood.m_count = brood.m_maxCount = 4;
        const auto pos = parent->getPos();
        for( float dx : { -1.f, 1.f } )
          for( float dz : { -1.f, 1.f } )
            brood.m_positions.push_back( { pos.x + dx, pos.y, pos.z + dz } );
        packs->spawnWave( parent, brood );
      }
    }
    if( getId() == 1666 && m_pSource->getTerritoryTypeId() == 160 )
      dividePudding( m_pSource->getAsBNpc() );
    m_actionResultBuilder->sendActionResults( { target->getAsChara() } );
    return;
  }
  bool darkArts = false;
  if( m_frozenTargets )
  {
    m_hitActors.clear();
    for( const auto& frozen : *m_frozenTargets )
    {
      auto target = frozen.actor;
      if( !target || !target->isAlive() || target->getTerritoryId() != m_pSource->getTerritoryId() ||
          target->getDeathCount() != frozen.deathCount || !m_pSource->canResolveAction( *target ) ||
          !preFilterActor( *target ) )
        continue;
      m_hitActors.push_back( target );
    }
  }
  else
  {
    snapshotAffectedActors( m_hitActors );
  }
  if( auto owner = m_pSource->getAsPlayer() )
  {
    if( Astrologian::deck( getId() ) )
      return Astrologian::play( *owner, getId(), m_pTarget, *m_actionResultBuilder );
    if( Machinist::special( getId() ) )
      return Machinist::execute( *owner, getId(), m_pos, *m_actionResultBuilder );
    if( getId() == 3611 && m_pTarget )
    {
      Astrologian::extend( *owner, *m_pTarget, 15000 );
      m_actionResultBuilder->sendActionResults( { m_pTarget } );
      return;
    }
    if( getId() == 3616 )
      Astrologian::party( *owner, *owner, 10.f, [&]( auto member ) { Astrologian::extend( *owner, *member, 5000 ); } );
    if( getId() == 3613 )
    {
      owner->setAutoattack( false );
      m_lutEntry.curePotency = 0;
    }
    if( getId() == 2884 ) owner->setAutoattack( false );
    if( getId() == 2880 || getId() == 3604 || getId() == 3605 || getId() == 3628 || getId() == 3629 )
    {
      const auto stance = getId() == 2880 ? 858 : getId() == 3604 ? 839 : getId() == 3605 ? 840 : getId() == 3628 ? 751 : 743;
      if( owner->hasStatusEffect( stance ) )
      {
        owner->removeSingleStatusEffectById( stance );
        m_actionResultBuilder->sendActionResults( { m_pSource } );
        return;
      }
      if( stance == 743 ) owner->removeSingleStatusEffectById( DarkKnight::Weapon );
    }
    if( !m_hitActors.empty() )
    {
      if( getId() >= 3617 && getId() <= 3643 )
        darkArts = DarkKnight::enhance( *owner, getId(), m_lutEntry, isCorrectCombo(), *m_actionResultBuilder );
      if( getId() == 3610 ) owner->removeSingleStatusEffectById( 815 );
      // Roll once on a successful heal, independently of the number of recipients.
      if( ( getId() == 120 || getId() == 135 ) &&
          traitLevel( *owner, ClassJob::Conjurer ) >= ( getId() == 120 ? 32 : 44 ) && Arcanist::roll( 15 ) )
        m_actionResultBuilder->applyStatusEffectSelf( getId() == 120 ? 155 : 156, 15000, 0, {}, Arcanist::buff, true );
      if( getId() == 3594 && traitLevel( *owner, ClassJob::Astrologian ) >= 36 && Arcanist::roll( 15 ) )
        m_actionResultBuilder->applyStatusEffectSelf( 815, 15000, 0, {}, Arcanist::buff, true );
      if( ( getId() == 3595 || getId() == 3601 ) && owner->hasStatusEffect( Astrologian::Nocturnal ) )
        m_lutEntry.curePotency = getId() == 3595 ? 250 : 150;
      if( getId() == 3614 )
        m_lutEntry.curePotency = 1000 - 600ull * getHitChara()->getHp() / std::max( 1u, getHitChara()->getMaxHp() );
    }
    if( !m_hitActors.empty() )
      BlackMagic::onHit( *owner, getId(), m_lutEntry, *m_actionResultBuilder, !hasCastTime() && !m_swiftcast );
    if( ( getId() == 62 || getId() == 74 ) && !owner->hasStatusEffect( Monk::Balance ) && !owner->hasStatusEffect( Monk::Opo ) )
      m_lutEntry.statuses.target.clear();
    if( Ninja::sign( getId() ) || getId() == 3546 || getId() == 4262 || getId() == 2272 )
    {
      if( Ninja::sign( getId() ) )
        Ninja::gesture( *owner, getId(), *m_actionResultBuilder );
      else if( getId() != 2272 )
        Monk::advance( *owner, getId(), *m_actionResultBuilder );
      m_actionResultBuilder->sendActionResults( { m_pSource } );
      return;
    }
    if( getId() == 2262 )
    {
      Dragoon::moveTo( *owner, m_pos );
      m_actionResultBuilder->setCastPosition( m_pos, owner->getRotUInt16() );
      m_actionResultBuilder->sendActionResults( { m_pSource } );
      return;
    }
    if( getId() == 2270 )
    {
      // Doton has periodic damage only. Its area stays at the cast location.
      handleStatusEffects();
      m_actionResultBuilder->sendActionResults( { m_pSource } );
      return;
    }
    if( ( getId() == 60 || getId() == 63 || getId() == 73 ) && !m_lutEntry.statuses.caster.empty() )
    {
      const auto stance = m_lutEntry.statuses.caster.front().id;
      if( owner->hasStatusEffect( stance ) )
      {
        owner->removeSingleStatusEffectById( stance );
        m_actionResultBuilder->sendActionResults( { m_pSource } );
        return;
      }
    }
    switch( getId() )
    {
      case 58: owner->setHaymakerUntil( 0 ); break;
      case 69: owner->removeStatusEffectById( { Monk::Opo, Monk::Raptor, Monk::Coeurl } ); break;
      case 3640:
      case 71:
        if( m_pTarget && !m_hitActors.empty() ) Dragoon::land( *owner, m_pTarget.get() );
        break;
      case 3544: case 3547:
        owner->removeSingleStatusEffectById( Monk::FifthChakra );
        break;
      case 3563:
        if( !m_hitActors.empty() && isCorrectCombo() )
          if( auto remaining = Dragoon::remaining( *owner, Ninja::Huton ) )
          {
            auto huton = owner->getStatusEffectById( Ninja::Huton );
            m_actionResultBuilder->replaceStatusEffectSelf( huton, Ninja::Huton, std::min( 70000u, remaining + 30000u ),
                                                           0, {}, Monk::Buff );
          }
        break;
      case 155:
        if( m_pTarget && !m_hitActors.empty() )
          Dragoon::land( *owner, m_pTarget.get() );
        m_actionResultBuilder->sendActionResults( m_hitActors );
        return;
      case 112:
        if( !m_hitActors.empty() ) Dragoon::land( *owner, nullptr, 10.f );
        break;
      case 145: owner->setAutoattack( false ); break;
      case 3615: case 2890: case 2871:
      case 162:
        if( m_pTarget )
        {
          auto main = std::find( m_hitActors.begin(), m_hitActors.end(), m_pTarget );
          if( main != m_hitActors.end() ) std::iter_swap( main, m_hitActors.begin() );
        }
        break;
      case 165: case 170: case 180:
        // The 3.3 Summon effect is 0x1D, directed at the caster.
        m_actionResultBuilder->startCombo( m_pSource, getId() );
        m_actionResultBuilder->sendActionResults( { m_pSource } );
        return;
      case 184:
        owner->summon().execute( *owner, getId(), m_pTarget );
        m_actionResultBuilder->sendActionResults( m_hitActors );
        return;
      case 3587:
        owner->summon().execute( *owner, getId(), m_pTarget );
        Arcanist::grant( *owner, *m_actionResultBuilder, Arcanist::Flow );
        break;
    }
  }
  if( m_pSource->isPlayer() && ( getId() == 174 || getId() == 3585 ) )
  {
    if( m_pTarget )
      m_actionResultBuilder->setMainTarget( m_pTarget->getId() );
    if( m_pTarget && getId() == 3585 )
      Arcanist::deploy( *this, m_pSource, m_pTarget );
    else if( m_pTarget && Arcanist::spread( *this, *m_pSource, *m_pTarget ) )
      Arcanist::grant( *m_pSource, *m_actionResultBuilder, Arcanist::Trail );
    m_actionResultBuilder->sendActionResults( m_hitActors );
    return;
  }
  if( m_pSource->isPlayer() && ( getId() == 179 || getId() == 188 || getId() == 3639 ) )
  {
    // The persistent field owns the ticks. Never apply the area potency on placement.
    m_actionResultBuilder->setCastPosition( m_pos, Common::Util::floatToUInt16Rot( m_rot ) );
    m_pSource->removeStatusEffectById( { 190, 298, 749 } );
    handleStatusEffects();
    m_actionResultBuilder->sendActionResults( { m_pSource } );
    return;
  }
  if( auto player = m_pSource->getAsPlayer(); player && !m_hitActors.empty() )
  {
    switch( getId() )
    {
      case 166:
        Arcanist::grant( *player, *m_actionResultBuilder, Arcanist::Flow );
        break;
      case 181:
        m_lutEntry.potency = Arcanist::fester( *player, *getHitChara() );
        if( !m_lutEntry.potency )
          break;
        [[fallthrough]];
      case 167: case 3578:
        if( std::any_of( m_hitActors.begin(), m_hitActors.end(), [&]( const auto& enemy ) {
              return player->isHostile( *enemy ) && enemy->getInvincibilityType() != Common::InvincibilityIgnoreDamage;
            } ) )
          Arcanist::grant( *player, *m_actionResultBuilder, Arcanist::Trail );
        break;
      case 26: case 28: // Oaths replace one another. Reusing the active oath cancels it.
      {
        const bool cancel = player->hasStatusEffect( getId() == 26 ? 78 : 79 );
        player->removeStatusEffectById( { 78, 79 } );
        if( cancel )
        {
          m_actionResultBuilder->sendActionResults( m_hitActors );
          return;
        }
        break;
      }
      case 43: // Holmgang also anchors the caster against an immovable boss.
      {
        const auto victim = getHitChara()->getAsBNpc();
        if( victim && !victim->getRank() && !victim->hasFlag( Entity::Immobile ) )
          drawIn( *player, *victim );
        else
          m_lutEntry.statuses.target.clear();
        break;
      }
      case 48: case 3548:
        if( Warrior::toggle( *player, *this ) )
        {
          m_actionResultBuilder->sendActionResults( m_hitActors );
          return;
        }
        break;
      case 52:
        Warrior::onAction( *player, *this );
        m_actionResultBuilder->sendActionResults( m_hitActors );
        return;
      case 38: case 44: case 3551:
        Warrior::onAction( *player, *this );
        break;
      case 3552:
        if( player->hasStatusEffect( Deliverance ) )
        {
          m_lutEntry.curePotency = 0;
          m_lutEntry.restoreTP = 200;
        }
        break;
      case 130:
        for( const auto& enemy : player->getHateList() )
          if( auto npc = enemy ? enemy->getAsBNpc() : nullptr )
            npc->hateListUpdate( m_pSource, -static_cast< int32_t >( npc->hateListGetValue( m_pSource ) / 2 ) );
        break;
      case 140: // Benediction has no potency or critical roll.
      {
        auto recipient = getHitChara();
        m_actionResultBuilder->heal( recipient, recipient, recipient->getMaxHp(), TypeRecoverHp );
        m_actionResultBuilder->sendActionResults( m_hitActors );
        return;
      }
    }
  }
  if( m_pSource->isPlayer() && getId() == Dragoon::ElusiveJump )
  {
    Dragoon::retreat( *m_pSource->getAsPlayer() );
    m_actionResultBuilder->sendActionResults( m_hitActors );
    return;
  }
  const auto blastPotency = resolveMonoliths( *this );

  // A target can disappear or become untargetable during the cast (e.g. a closing clam).
  // Single-target damage scripts expect getHitChara() to return a live target.
  if( m_hitActors.empty() && m_castType == Common::CastType::SingleTarget && m_canTargetHostile )
  {
    m_actionResultBuilder->sendActionResults( m_hitActors );
    return;
  }

  auto& scriptMgr = Common::Service< Scripting::ScriptMgr >::ref();
  const bool hasLutEntry = m_lutEntry.isValid();
  const bool hasScript = !m_enemySkill && scriptMgr.onExecute( *this );

  if( !hasScript && !hasLutEntry )
  {
    if( auto player = m_pSource->getAsPlayer() )
      Manager::PlayerMgr::sendUrgent( *player, "missing lut entry for action#{}", getId() );
    return;
  }

  if( !hasScript )
    m_enableGenericHandler = true;

  // Report the post-cost resources once, with the hit feedback, as in the 3.3 action flow.
  Network::Util::Packet::sendHudParam( *m_pSource );

  if( !m_enableGenericHandler || !hasLutEntry || m_hitActors.empty() )
  {
    handleStatusEffects();
    if( !m_enemySkill )
      scriptMgr.onAfterBuildEffect( *this );
    // send any effect packet added by script or an empty one just to play animation for other players
    m_actionResultBuilder->sendActionResults( m_hitActors );
    return;
  }

  // no script exists but we have a valid lut entry
  if( auto player = getSourceChara()->getAsPlayer() )
  {
    Manager::PlayerMgr::sendDebug( *player, "Hit target: pot: {} (c: {}, f: {}, r: {}), heal pot: {}, mpp: {}",
                                   m_lutEntry.potency, m_lutEntry.comboPotency, m_lutEntry.flankPotency, m_lutEntry.rearPotency,
                                   m_lutEntry.curePotency, m_lutEntry.restoreMPPercentage );
  }

  const bool combo = isCorrectCombo();
  constexpr uint32_t LifeSurge = 116;
  const bool surge = isWeaponskill() && m_lutEntry.potency && m_pSource->hasStatusEffect( LifeSurge );
  const bool applyAdditionalEffects = !m_lutEntry.potency || !isComboAction() || combo;
  auto potency = combo ? m_lutEntry.comboPotency : m_lutEntry.potency;
  if( auto player = m_pSource->getAsPlayer() )
    Dragoon::onHit( *player, *this, potency );
  if( blastPotency )
    potency = blastPotency;
  if( m_lutEntry.potencyStatus && m_pSource->hasStatusEffect( m_lutEntry.potencyStatus ) )
  {
    potency = m_lutEntry.enhancedPotency;
    m_pSource->removeSingleStatusEffectById( m_lutEntry.potencyStatus );
  }

  if( m_pSource->isBattleNpc() && m_pSource->getTerritoryTypeId() == 159 )
  {
    if( getId() == 945 )
      m_pSource->removeSingleStatusEffectById( 211 );
    // Everyone's Grudge snapshots Rancor on completion, including releases during the cast.
    if( getId() == 947 )
      if( auto stacks = m_pSource->getStatusEffectById( 351 ) )
      {
        potency *= 1 + 4 * stacks->getParam();
        m_pSource->removeSingleStatusEffectById( 351 );
      }
  }
  bool reassembled = false;
  if( auto player = m_pSource->getAsPlayer(); player && Machinist::shot( getId() ) )
    reassembled = Machinist::fire( *player, getId(), m_lutEntry, m_targetId, potency );
  const bool assize = getId() == 3571 && m_pSource->isPlayer();
  uint16_t holyTargets = 0;
  for( auto& pTarget : m_hitActors )
  {
    if( assize && pTarget->isPlayer() )
    {
      const auto heal = calcHealing( m_lutEntry.curePotency );
      m_actionResultBuilder->heal( pTarget, pTarget, heal.first, heal.second );
      continue;
    }
    if( m_lutEntry.potency )
    {
      // Odin's Zantetsuken and the Behemoth's Ecliptic Meteor are current-HP attacks.
      if( ( getId() == 780 || getId() == 776 ) && m_pSource->isBattleNpc() )
      {
        const auto nameId = m_pSource->getAsBNpc()->getBNpcNameId();
        if( getId() == 780 && nameId == 887 && m_pSource->getFateId() >= 196 && m_pSource->getFateId() <= 207 )
        {
          m_actionResultBuilder->fixedDamage( pTarget, pTarget->getHp() );
          continue;
        }
        if( getId() == 776 && nameId == 655 && m_pSource->getFateId() == 506 )
        {
          m_actionResultBuilder->fixedDamage( pTarget, pTarget->getHp() > 0 ? pTarget->getHp() - 1 : 0 );
          continue;
        }
      }
      // Both Dzemael Eyes deal a fixed amount per victim. Crystal Veil
      // has a different reduction for ordinary attacks.
      if( ( getId() == 951 || getId() == 1114 ) && m_pSource->isBattleNpc() &&
          m_pSource->getAsBNpc()->getBNpcNameId() == 1397 && m_pSource->getTerritoryTypeId() == 171 )
      {
        m_actionResultBuilder->fixedDamage( pTarget, pTarget->hasStatusEffect( 322 ) ? 101 : 1001 );
        continue;
      }
      // 100 Needles and 1000 Needles share a fixed total among actual hits.
      if( ( getId() == 502 || getId() == 503 ) && m_pSource->isBattleNpc() )
      {
        m_actionResultBuilder->fixedDamage( pTarget, potency / static_cast< uint32_t >( m_hitActors.size() ) );
        continue;
      }
      // Qarn Hard needles share a fixed damage pool among the players hit.
      if( m_pSource->isBattleNpc() && m_pSource->getTerritoryTypeId() == 367 )
      {
        const auto baseId = m_pSource->getAsBNpc()->getBNpcBaseId();
        uint32_t pool = 0;
        if( getId() == 3104 && baseId == 3346 )
          pool = 5000;
        else if( getId() == 3106 && baseId == 3348 )
          pool = 3000;
        else if( getId() == 3105 && baseId == 3348 )
          pool = 100000;
        if( pool )
        {
          const auto hits = static_cast< uint32_t >( std::max< size_t >( 1, m_hitActors.size() ) );
          m_actionResultBuilder->fixedDamage( pTarget, pool / hits );
          continue;
        }
      }
      auto hitPotency = potency;
      if( getId() == 2890 && m_pSource->isPlayer() )
        hitPotency = ( pTarget == m_pTarget ? 100 : 0 ) + 200 / m_hitActors.size();
      if( ( getId() == 139 || getId() == 162 || getId() == 3615 ) && m_pSource->isPlayer() )
        hitPotency = potency * ( 10 - std::min< uint16_t >( 5, holyTargets++ ) ) / 10;
      if( getId() == 29 && m_pSource->isPlayer() )
        hitPotency = potency * m_pSource->getHp() / std::max( 1u, m_pSource->getMaxHp() );
      if( ( getId() == 651 || getId() == 4999 ) && m_pSource->isBattleNpc() ) // Geocrush and Meteor Impact
      {
        const auto distance = Common::Util::distance( m_pos, pTarget->getPos() );
        hitPotency = static_cast< uint32_t >( potency * ( 1.f - std::min( distance / 30.f, 0.65f ) ) );
      }
      else if( getId() == 1112 && m_pSource->isBattleNpc() ) // Bottomless Desert, before the pull
      {
        const auto distance = Common::Util::distance( m_pos, pTarget->getPos() );
        hitPotency = static_cast< uint32_t >( potency * ( 1.f - 0.3f * std::min( distance / 22.f, 1.f ) ) );
      }
      if( m_lutEntry.frontPotency || m_lutEntry.flankPotency || m_lutEntry.rearPotency )
      {
        const auto facing = facingFrom( pTarget->getPos(), pTarget->getRot(), m_pSource->getPos() );
        const auto positional = positionalPotency( m_lutEntry, facing );
        // The table gives absolute potency outside a combo. Preserve the combo bonus.
        if( positional > m_lutEntry.potency )
          hitPotency += positional - m_lutEntry.potency;
      }
      const bool bootshine = getId() == 53 && m_pSource->isPlayer() &&
        ( m_pSource->hasStatusEffect( Monk::Opo ) || m_pSource->hasStatusEffect( Monk::Balance ) ) &&
        facingFrom( pTarget->getPos(), pTarget->getRot(), m_pSource->getPos() ) == Facing::Rear;
      const auto damage = calcDamage( hitPotency, surge || bootshine || ( reassembled && pTarget == m_hitActors.front() ) );
      m_actionResultBuilder->damage( m_pSource, pTarget, damage.first, damage.second );
      if( m_pSource->isPlayer() && ( ( getId() == 3641 && darkArts ) ||
          ( getId() == 3632 && combo && m_pSource->hasStatusEffect( DarkKnight::Grit ) ) ) )
      {
        auto drain = std::min( damage.first, pTarget->getHp() );
        if( getId() == 3632 && m_pSource->getEffectiveLevel() < 48 ) drain /= 2;
        if( drain && pTarget->getInvincibilityType() != Common::InvincibilityIgnoreDamage )
          m_actionResultBuilder->heal( pTarget, m_pSource, drain, TypeRecoverHp, ActionResultFlag::EffectOnSource );
      }
      if( getId() == 3566 && m_pSource->isPlayer() )
        for( int strike = 1; strike < 3; ++strike )
        {
          const auto extra = calcDamage( hitPotency );
          m_actionResultBuilder->damage( m_pSource, pTarget, extra.first, extra.second );
        }
      if( getId() == 72 && m_pSource->isPlayer() && damage.first )
        for( const auto& [ slot, status ] : pTarget->getStatusEffectMap() )
        {
          const auto flags = status->getFlag();
          if( ( flags & static_cast< uint32_t >( StatusEffectFlag::BuffCategory ) ) &&
              ( flags & static_cast< uint32_t >( StatusEffectFlag::CanDispel ) ) )
          {
            pTarget->removeStatusEffect( slot );
            break;
          }
        }
      if( getId() == 167 && m_pSource->isPlayer() && damage.first &&
          pTarget->getInvincibilityType() != Common::InvincibilityIgnoreDamage )
      {
        const auto siphon = traitLevel( *m_pSource, ClassJob::Arcanist ) >= 36 ? 200 : 100;
        m_actionResultBuilder->heal( pTarget, m_pSource, std::min( damage.first, pTarget->getHp() ) / 2,
                                     TypeRecoverHp, ActionResultFlag::EffectOnSource );
        m_actionResultBuilder->restoreMP( pTarget, m_pSource,
          Math::CalcStats::calcMpRefresh( siphon, m_pSource->getEffectiveLevel() ), ActionResultFlag::EffectOnSource );
      }
      if( getId() == 7 && m_pSource->isPlayer() && m_pSource->hasStatusEffect( 78 ) && damage.first )
      {
        const auto extra = Math::CalcStats::calcActionDamage( *m_pSource, 50, BaseParam::Strength,
                                                              m_pSource->getPhysicalWeaponDamage() );
        m_actionResultBuilder->damage( m_pSource, pTarget, static_cast< uint32_t >( extra.first ), extra.second );
      }
      if( ( surge || m_lutEntry.drain ) && pTarget == m_hitActors.front() )
      {
        const auto drain = std::min( { damage.first, pTarget->getHp(), m_pSource->getMaxHp() / 10 } );
        if( drain && pTarget->getInvincibilityType() != Common::InvincibilityIgnoreDamage )
          m_actionResultBuilder->heal( pTarget, m_pSource, drain, Common::TypeRecoverHp, ActionResultFlag::EffectOnSource );
        if( surge )
          m_pSource->removeSingleStatusEffectById( LifeSurge );
      }
      if( m_lutEntry.knockback && damage.first && pTarget->isPlayer() )
        m_actionResultBuilder->knockback( pTarget, m_lutEntry.knockback, 0.f );
      if( damage.first && ( ( getId() == 2888 && m_pSource->isPlayer() ) ||
          ( ( getId() == 638 || getId() == 793 ) && m_pSource->isBattleNpc() &&
            Entity::SummonedPet::identify( *m_pSource->getAsBNpc() ) ) ) )
        if( auto mob = pTarget->getAsBNpc(); mob && !mob->getRank() && !mob->hasFlag( Entity::Immobile ) )
          mob->knockback( m_pSource->getPos(), 15.f );
      if( !applyAdditionalEffects )
        continue;

      if( combo && pTarget == m_hitActors.front() )
        m_actionResultBuilder->comboSucceed( m_pSource );

      if( m_lutEntry.curePotency && !assize )
      {
        const auto heal = calcHealing( m_lutEntry.curePotency );
        m_actionResultBuilder->heal( pTarget, m_pSource, heal.first, heal.second, ActionResultFlag::EffectOnSource );
      }

      if( !m_lutEntry.nextCombo.empty() )
        m_actionResultBuilder->startCombo( m_pSource, getId() );
    }
    else if( m_lutEntry.curePotency )
    {
      const auto heal = calcHealing( m_lutEntry.curePotency );
      m_actionResultBuilder->heal( pTarget, pTarget, heal.first, heal.second );
    }

    // Only the first target carries the caster's resource recovery.
    if( pTarget == m_hitActors.front() && m_lutEntry.restoreTP )
      m_actionResultBuilder->restoreTP( pTarget, m_lutEntry.restoreTP );
    if( m_lutEntry.cleanse && pTarget->isAlive() )
      pTarget->removeSingleStatusEffectByFlag( Common::StatusEffectFlag::CanDispel );

  }
  if( m_pSource->isPlayer() && !m_hitActors.empty() )
    Monk::finishStrike( *m_pSource->getAsPlayer(), getId(), *m_actionResultBuilder );
  if( m_pSource->isPlayer() && !m_hitActors.empty() )
    BlackMagic::transition( m_pSource, getId(), m_actionResultBuilder );
  if( m_pSource->isPlayer() && ( getId() == 185 || getId() == 186 ) )
    m_pSource->removeSingleStatusEffectById( 792 );
  if( m_pSource->isPlayer() && getId() == 3582 )
    m_pSource->removeSingleStatusEffectById( Arcanist::Trance );
  if( m_lutEntry.restoreMPPercentage && ( assize || applyAdditionalEffects ) )
  {
    const auto amount = m_pSource->getMaxMp() * m_lutEntry.restoreMPPercentage / 100;
    m_actionResultBuilder->restoreMP( m_hitActors.front(), m_pSource, amount, ActionResultFlag::EffectOnSource );
  }

  if( !m_castOrigin && !m_hitActors.empty() && getHitChara()->isHostile( *m_pSource ) )
    m_pSource->removeStatusEffectByFlag( Common::StatusEffectFlag::RemoveOnSuccessfulHit );

  handleStatusEffects();

  if( !m_enemySkill )
    scriptMgr.onAfterBuildEffect( *this );

  m_actionResultBuilder->sendActionResults( m_hitActors );
  if( m_lutEntry.drawIn )
    for( const auto& hit : m_hitActors )
      if( auto victim = hit->getAsPlayer() )
        drawIn( *m_pSource, *victim );
}

void Action::Action::applyStatusEffect( Entity::CharaPtr& target, const StatusEntry& status, bool toSource )
{
  if( m_pSource->isPlayer() )
  {
    const bool balance = m_pSource->hasStatusEffect( Monk::Balance );
    if( toSource && status.id >= Monk::Opo && status.id <= Monk::Coeurl && balance ) return;
    if( getId() == 2258 && facingFrom( target->getPos(), target->getRot(), m_pSource->getPos() ) != Facing::Rear ) return;
  }
  if( m_pSource->isPlayer() && target->isBattleNpc() && !toSource &&
      ( m_lutEntry.interruptCast || status.id == 2 || status.id == 3 || status.id == 7 ||
        status.id == 13 || status.id == 14 || status.id == 240 || status.id == 9 ) )
  {
    auto cast = target->getCurrentAction();
    if( cast && resistsCastControl( cast->getId(), target->getTerritoryTypeId() ) )
      return;
    // The ranked Void Soulcounter's Enthunder is interruptible.
    if( target->getTerritoryTypeId() == 363 && cast && cast->getId() == 1884 &&
        !target->hasStatusEffect( 426 ) && ( status.id == 2 || m_lutEntry.interruptCast ) )
      cast->interrupt();
    if( target->getAsBNpc()->getRank() && ( !m_lutEntry.interruptCast || !cast || cast->getId() != 430 ) )
      return;
  }
  if( status.requiresHit && m_hitActors.empty() )
    return;

  if( status.chance < 100 )
  {
    auto& rngMgr = Common::Service< Common::Random::RNGMgr >::ref();
    if( rngMgr.getRandGenerator< int >( 1, 100 ).next() > status.chance )
      return;
  }

  // Prefer our own instance when different casters can apply the same status.
  Sapphire::StatusEffect::StatusEffectPtr pExisting;
  for( const auto& [ slot, pEffect ] : target->getStatusEffectMap() )
  {
    if( pEffect->getId() != status.id )
      continue;

    if( !pExisting )
      pExisting = pEffect;
    if( pEffect->getSrcActorId() == m_pSource->getId() )
    {
      pExisting = pEffect;
      break;
    }
  }

  if( status.id == 374 && m_pSource->isBattleNpc() && m_pSource->getTerritoryTypeId() == 160 )
  {
    // Hound spits and Symond's shot build one shared crystal stack.
    const auto stacks = std::min< uint8_t >( 3, pExisting ? pExisting->getParam() + 1 : 1 );
    if( pExisting )
      m_actionResultBuilder->replaceStatusEffect( pExisting, target, status.id, status.duration, stacks,
                                                  status.modifiers, status.flag, false, status.groundAOE );
    else
      m_actionResultBuilder->applyStatusEffect( target, status.id, status.duration, stacks, status.modifiers, status.flag );
    return;
  }

  if( ( status.id == 302 || status.id == 303 ) && m_pSource->isBattleNpc() )
  {
    const auto stacks = std::min< uint8_t >( 9, pExisting ? pExisting->getParam() + 1 : 1 );
    m_actionResultBuilder->applyStatusEffect( target, status.id, status.duration, stacks, status.modifiers, status.flag );
    return;
  }

  const auto policy = getStatusRefreshPolicy( status.statusRefreshPolicy, toSource );
  auto duration = status.duration;
  bool replace = false;
  switch( policy )
  {
    case StatusRefreshPolicy::Stack:
      break;
    case StatusRefreshPolicy::ReplaceOrApply:
    {
      const bool sameCasterOnly = status.flag & static_cast< uint32_t >( StatusEffectFlag::ReplaceSameCaster );
      replace = pExisting && ( !sameCasterOnly || pExisting->getSrcActorId() == m_pSource->getId() );
      break;
    }
    case StatusRefreshPolicy::Extend:
    case StatusRefreshPolicy::ExtendOrApply:
    {
      if( !pExisting && policy == StatusRefreshPolicy::Extend )
        return;

      const auto now = Common::Util::getTimeMs();
      const auto expires = pExisting ? pExisting->getStartTimeMs() + pExisting->getDuration() : now;
      const auto remaining = expires > now ? expires - now : 0;
      duration = static_cast< uint32_t >( std::min< uint64_t >( duration + remaining, status.maxDuration ) );
      break;
    }
    case StatusRefreshPolicy::Reject:
      if( pExisting )
        return;
      break;
    default:
      // Custom effects are handled by the action script.
      return;
  }

  if( !status.replaces.empty() )
    target->removeStatusEffectById( status.replaces );

  auto ground = status.groundAOE;
  ground.actionId = getId();
  ground.radius = m_effectRange;
  if( toSource && ( status.flag & static_cast< uint32_t >( StatusEffectFlag::GroundTarget ) ) && ground.vfxId )
  {
    // Razed Earth ticks for 20 independently of Earthen Fury's 200 potency impact.
    const auto potency = status.id == 312 && getId() == 791 ? 20u :
                         ground.aoeType == GroundAOEType::Damage ? m_lutEntry.potency : m_lutEntry.curePotency;
    m_pSource->createAreaObject( getId(), potency, ground.vfxId, m_effectRange, m_pos );
  }

  const uint8_t param = getId() == 2270 && m_pSource->hasStatusEffect( Ninja::Kassatsu ) ? 1 : 0;
  if( replace )
    m_actionResultBuilder->replaceStatusEffect( pExisting, target, status.id, duration, param, status.modifiers,
                                                status.flag, toSource, ground );
  else
    m_actionResultBuilder->applyStatusEffect( target, status.id, duration, param, status.modifiers, status.flag,
                                              toSource, policy != StatusRefreshPolicy::Stack, ground );
}

void Action::Action::handleStatusEffects()
{
  if( !m_actionResultBuilder || ( isComboAction() && !isCorrectCombo() ) )
    return;

  for( const auto& status : m_lutEntry.statuses.caster )
    applyStatusEffect( m_pSource, status, true );

  for( auto& pActor : m_hitActors )
  {
    for( const auto& status : m_lutEntry.statuses.target )
      applyStatusEffect( pActor, status, false );
  }
}

static bool failRequest( RequestFailure* failure, RequestFailure reason )
{
  if( failure )
  {
    *failure = reason;
  }
  return false;
}

bool Action::Action::checkCast( RequestFailure* failure ) const
{
  if( auto player = m_pSource->getAsPlayer() )
  {
    if( !BlackMagic::canCast( *player, getId() ) || !Monk::canUse( *player, getId() ) ||
        !Ninja::canUse( *player, getId() ) || !DarkKnight::canUse( *player, getId() ) ||
        !Machinist::canUse( *player, getId() ) || !Astrologian::canUse( *player, getId(), m_pTarget ) ) return false;
    switch( getId() )
    {
      case 36: // Mercy Stroke
      case 2875:
      case 103: case 2246:
        if( !m_pTarget || !m_pTarget->isAlive() || !player->isHostile( *m_pTarget ) ||
            5ull * m_pTarget->getHp() >= m_pTarget->getMaxHp() ) return false;
        break;
      case 105:
        if( player->isInCombat() || player->hasStatusEffect( 135 ) ||
            player->hasStatusEffect( 137 ) || player->hasStatusEffect( 139 ) ) return false;
        break;
      case 112:
        if( player->hasStatusEffectByFlag( StatusEffectFlag::LockMovement ) ) return false;
        break;
      case 114: case 115: case 116:
        if( !player->getMp() ) return false;
        break;
      case 3611: case 3612:
      case 155: case 160: case 2249: case 3564: case 3565:
        if( !m_pTarget || m_pTarget == m_pSource || !m_pTarget->isPlayer() || !player->getPartyId() ||
            player->getPartyId() != m_pTarget->getAsPlayer()->getPartyId() ||
            Common::Util::distance( player->getPos(), m_pTarget->getPos() ) > m_range + m_pTarget->getRadius() ) return false;
        if( getId() == 155 && player->hasStatusEffectByFlag( StatusEffectFlag::LockMovement ) ) return false;
        if( getId() == 160 && ( m_pTarget->hasStatusEffect( 170 ) || m_pTarget->hasStatusEffect( 171 ) ) ) return false;
        if( getId() == 3564 && ( m_pTarget->hasStatusEffect( 788 ) || m_pTarget->hasStatusEffect( 787 ) ||
                                  player->hasStatusEffect( 787 ) || player->hasStatusEffect( 788 ) ) ) return false;
        break;
      case 2864: case 2865: case 3639:
        if( !Dragoon::destination( *player, m_pos, getId() == 3639 ? 15.f : 25.f ) ) return false;
        break;
      case 2262:
        if( !Dragoon::destination( *player, m_pos ) ) return false;
        break;
      case 3640: case 2890: case 3615: case 2871:
      case 71: case 2250: case 2258: case 2265: case 2266: case 2267: case 2268: case 2271: case 3543: case 3547:
        if( !m_pTarget || !player->isHostile( *m_pTarget ) ||
            Common::Util::distance( player->getPos(), m_pTarget->getPos() ) > m_range + m_pTarget->getRadius() + player->getRadius() )
          return false;
        break;
      case 3558: case 3560:
        if( !player->hasStatusEffect( TheWanderersMinuetStatus ) ) return false;
        break;
      case 3561:
        if( !m_pTarget || ( m_pTarget != m_pSource &&
            !( m_pTarget->isPlayer() && player->getPartyId() && player->getPartyId() == m_pTarget->getAsPlayer()->getPartyId() ) &&
            !( m_pTarget->isBattleNpc() && m_pTarget->getAsBNpc()->getBuddyOwner() == player ) ) ) return false;
        break;
      case 165: case 170: case 171: case 176: case 180: case 183: case 184: case 3587:
        if( !player->summon().canCast( *player, getId(), m_pTarget ) ) return false;
        break;
      case 166: case 3581: case 3586:
        if( m_pTarget != m_pSource ) return false;
        if( getId() == 3581 && ( player->hasStatusEffect( Arcanist::Trance ) ||
            !Arcanist::spend( *player, Arcanist::Trail, false ) ) ) return false;
        break;
      case 169:
        if( !m_pTarget || !player->isHostile( *m_pTarget ) || m_pTarget->hasStatusEffect( 182 ) ||
            m_pTarget->hasStatusEffect( 410 ) ) return false;
        break;
      case 174: case 181:
        if( !m_pTarget || !player->isHostile( *m_pTarget ) || !Arcanist::fester( *player, *m_pTarget ) ) return false;
        break;
      case 175: case 3585:
        if( !m_pTarget || !m_pTarget->isPlayer() || m_pTarget == m_pSource || !player->getPartyId() ||
            m_pTarget->getAsPlayer()->getPartyId() != player->getPartyId() ) return false;
        break;
      case 179: case 188:
        if( !std::isfinite( m_pos.x ) || !std::isfinite( m_pos.y ) || !std::isfinite( m_pos.z ) ||
            Common::Util::distance( player->getPos(), m_pos ) > m_range + player->getRadius() ) return false;
        break;
      case 3582:
        if( !Arcanist::attunes( *player ) || !player->hasStatusEffect( Arcanist::Trance ) ) return false;
        break;
      case 27:
        if( !m_pTarget || !m_pTarget->isPlayer() || m_pTarget == m_pSource || !player->getPartyId() ||
            player->getPartyId() != m_pTarget->getAsPlayer()->getPartyId() || m_pTarget->hasStatusEffect( 81 ) ||
            Common::Util::distance( player->getPos(), m_pTarget->getPos() ) >= 10.f )
          return false;
        break;
      case 43:
        if( !m_pTarget || !m_pTarget->isBattleNpc() || !player->isHostile( *m_pTarget ) )
          return false;
        break;
      case 49: case 50: case 51:
        if( !player->hasStatusEffect( Defiance ) ) return false;
        break;
      case 3549: case 3550:
        if( !player->hasStatusEffect( Deliverance ) ) return false;
        break;
      case 52: case 3552:
        if( !player->hasStatusEffect( Defiance ) && !player->hasStatusEffect( Deliverance ) ) return false;
        break;
      case 53: // Bootshine against the trial stones in Harder than Rock.
        if( hasClientsideTarget() )
        {
          const auto layout = static_cast< uint32_t >( m_targetId );
          if( layout < 4068717 || layout > 4068720 )
            break;
          const auto quest = player->getQuest( 66090 );
          const auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::Level >( layout );
          if( !quest || quest->getSeq() != 3 || !row || row->data().TerritoryType != player->getTerritoryTypeId() )
            return false;
          const auto& level = row->data();
          if( Common::Util::distance( player->getPos(), { level.TransX, level.TransY, level.TransZ } ) >
              m_range + player->getRadius() )
            return false;
        }
        break;
      case 120: // Validate the recipient before spending a Cure proc.
        if( hasClientsideTarget() )
        {
          // Trial by Water uses a client-side event NPC, not a combat actor.
          const auto quest = player->getQuest( 65628 );
          const auto layout = static_cast< uint32_t >( m_targetId );
          if( !quest || quest->getSeq() != 4 || layout != 3854494 )
            return false;
          auto pLevel = Common::Service< Data::ExdData >::ref().getRow< Excel::Level >( layout );
          if( !pLevel )
            return false;
          const auto& level = pLevel->data();
          if( level.BaseId != 1003001 || player->getTerritoryTypeId() != level.TerritoryType )
            return false;
          const Common::Vector3 targetPos{ level.TransX, level.TransY, level.TransZ };
          if( Common::Util::distance( player->getPos(), targetPos ) > m_range )
            return false;
          auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( player->getTerritoryId() );
          if( zone && zone->getNaviProvider() &&
              !zone->getNaviProvider()->visible( player->getPos(), targetPos, layout ) )
          {
            return failRequest( failure, RequestFailure::Obstructed );
          }
          break;
        }
        [[fallthrough]];
      case 135: case 131:
      case 140:
        if( !m_pTarget || !m_pTarget->isAlive() || player->isHostile( *m_pTarget ) )
        {
          return failRequest( failure, RequestFailure::InvalidTarget );
        }
        break;
    }
  }
  if( getId() == 191 && m_pSource->isPlayer() && m_pSource->getAsPlayer()->isInCombat() ) // Stoneskin II
    return false;
  if( auto player = m_pSource->getAsPlayer(); player && !Dragoon::canUse( *player, getId() ) )
    return false;
  if( !m_castOrigin && ( m_pSource->hasStatusEffectByFlag( StatusEffectFlag::LockActions ) ||
                         ( isSpell() && m_pSource->hasStatusEffect( 7 ) ) ||
                         ( isWeaponskill() && m_pSource->hasStatusEffect( 6 ) ) ) )
  {
    return failRequest( failure, RequestFailure::StatusDenied );
  }
  if( m_canTargetDead && !m_pTarget )
  {
    return failRequest( failure, RequestFailure::InvalidTarget );
  }

  const bool requiresLivingTarget = !m_canTargetDead;
  if( m_pTarget && ( m_pTarget->isAlive() != requiresLivingTarget ||
                     m_pSource->getTerritoryId() != m_pTarget->getTerritoryId() ||
                     m_pSource->getBoundEncounterId() != m_pTarget->getBoundEncounterId() ||
                     !m_pSource->canResolveAction( *m_pTarget, m_canTargetDead ) ) )
  {
    return failRequest( failure, RequestFailure::InvalidTarget );
  }

  // checkCast runs both at cast start and before resources are consumed.
  if( !m_castOrigin && m_pTarget && m_pTarget != m_pSource )
  {
    auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( m_pSource->getTerritoryId() );
    if( zone && zone->getNaviProvider() &&
        !zone->getNaviProvider()->visible( m_pSource->getPos(), m_pTarget->getPos(), m_pTarget->getId() ) )
    {
      return failRequest( failure, RequestFailure::Obstructed );
    }
  }

  return m_enemySkill || Common::Service< Scripting::ScriptMgr >::ref().canCast( *this );
}

bool Action::Action::preCheck( RequestFailure* failure )
{
  auto player = m_pSource->getAsPlayer();
  if( !player )
  {
    return checkCast();
  }

  if( failure )
  {
    *failure = RequestFailure::Unavailable;
  }
  if( !player->isAlive() )
  {
    return failRequest( failure, RequestFailure::ConditionDenied );
  }
  if( ( Ninja::sign( getId() ) || Ninja::result( getId() ) ) && player->getRecastGroup( Ninja::MudraSlot ) > 0.f )
  {
    return failRequest( failure, RequestFailure::RecastActive );
  }
  if( m_requestId && !m_pTarget && m_castType == CastType::SingleTarget && m_canTargetHostile &&
      !m_canTargetSelf && !hasClientsideTarget() && !m_actionData->data().SelectGround )
  {
    return failRequest( failure, RequestFailure::InvalidTarget );
  }
  if( !checkCast( failure ) )
  {
    return false;
  }
  if( hasResources() )
  {
    return true;
  }
  if( getId() == 158 )
  {
    return failRequest( failure, RequestFailure::InsufficientHp );
  }
  if( getId() == 162 ) // Flare uses a separate all-MP cost.
  {
    return failRequest( failure, RequestFailure::InsufficientMp );
  }
  switch( m_primaryCostType )
  {
    case ActionPrimaryCostType::MagicPoints:
      return failRequest( failure, RequestFailure::InsufficientMp );
    case ActionPrimaryCostType::TacticsPoints:
    case ActionPrimaryCostType::TacticsPoints1:
    case ActionPrimaryCostType::Sprint:
      return failRequest( failure, RequestFailure::InsufficientTp );
    default:
      return false;
  }
}

uint32_t Action::Action::getAdditionalData() const
{
  return m_additionalData;
}

void Action::Action::setAdditionalData( uint32_t data )
{
  m_additionalData = data;
}

// TODO: write something that can traverse comboparent in action parse
bool Action::Action::isCorrectCombo() const
{
  auto lastActionId = m_pSource->getLastComboActionId();

  if( lastActionId == 0 )
    return false;

  return m_actionData->data().ComboParent == lastActionId;
}

bool Action::Action::isComboAction() const
{
  return m_actionData->data().ComboParent != 0;
}

bool Action::Action::primaryCostCheck( bool subtractCosts )
{
  // Resolve these status costs after damage so Tornado Kick still benefits
  // from the third tier and each ninjutsu uses the validated sequence.
  if( m_pSource->isPlayer() )
  {
    if( Astrologian::card( getId() ) ) return Astrologian::canUse( *m_pSource->getAsPlayer(), getId(), m_pTarget );
    if( ( getId() == 3628 && m_pSource->hasStatusEffect( DarkKnight::Darkside ) ) ||
        ( getId() == 3629 && m_pSource->hasStatusEffect( DarkKnight::Grit ) ) ) return true;
    if( getId() == 3621 && m_pSource->hasStatusEffect( DarkKnight::UnleashReady ) )
    {
      if( subtractCosts ) m_pSource->removeSingleStatusEffectById( DarkKnight::UnleashReady );
      return true;
    }
  }
  if( m_pSource->isPlayer() && ( getId() == 3543 || Ninja::result( getId() ) ) )
    return Monk::canUse( *m_pSource->getAsPlayer(), getId() ) && Ninja::canUse( *m_pSource->getAsPlayer(), getId() );
  if( m_category == ActionCategory::LimitBreak )
    return canLimitBreak() && ( !subtractCosts || ( m_limitTier && endLimitBreak( true ) ) );
  // 3.3 marks Pod Burst and Sand Pillar (959) as type 2 with zero
  // cost. Rejecting that combination cancels the hit after the telegraph.
  if( m_pSource->isBattleNpc() && static_cast< uint8_t >( m_primaryCostType ) == 2 && !m_primaryCost )
    return true;

  if( m_pSource->isPlayer() && getId() == 158 )
  {
    const auto cost = std::max( 1u, m_pSource->getMaxHp() / 5 );
    if( m_pSource->getHp() <= cost ) return false;
    if( subtractCosts )
      m_pSource->setHp( m_pSource->getHp() - cost );
    return true;
  }
  if( m_pSource->isPlayer() && getId() == 162 )
  {
    if( m_pSource->getMp() < Math::CalcStats::calculateMpCost( *m_pSource, m_primaryCost ) ) return false;
    if( subtractCosts )
      m_pSource->setMp( 0 );
    return true;
  }
  if( m_pSource->isPlayer() && !hasCastTime() && !m_swiftcast && BlackMagic::freeCast( *m_pSource, getId() ) )
    return true;
  if( m_pSource->isPlayer() && getId() == 3581 )
    return Arcanist::spend( *m_pSource, Arcanist::Trail, subtractCosts );
  switch( m_primaryCostType )
  {
    case Common::ActionPrimaryCostType::TacticsPoints:
    case Common::ActionPrimaryCostType::TacticsPoints1:
    case Common::ActionPrimaryCostType::Sprint:
    {
      auto curTp = m_pSource->getTp();

      const auto tpCost = isWeaponskill() && m_pSource->hasStatusEffect( DarkKnight::Weapon ) ?
                          m_primaryCost * 80 / 100 : m_primaryCost;
      if( curTp < tpCost )
        return false;

      if( subtractCosts && tpCost )
        m_pSource->setTp( curTp - tpCost );

      return true;
    }

    case Common::ActionPrimaryCostType::MagicPoints:
    {
      auto curMp = m_pSource->getMp();
      
      if( m_pSource->isPlayer() && getId() == 186 && m_pSource->hasStatusEffect( 166 ) )
      {
        if( subtractCosts )
          m_pSource->removeSingleStatusEffectById( 166 );
        return true;
      }
      const auto cheapRuin = getId() == 3579 && m_pSource->isPlayer() && m_pSource->hasStatusEffect( Arcanist::Trance );
      auto cost = Math::CalcStats::calculateMpCost( *m_pSource, cheapRuin ? 2 : m_primaryCost );
      if( isSpell() && m_pSource->hasStatusEffect( 841 ) ) cost = cost * 75 / 100;

      // Elemental aspect cost modifiers.
      // Modifier order is the same as the action aspect order, so we can just add the action aspect to the enum value of the first modifier to get the correct one.
      auto modifier = static_cast< Common::ParamModifier >( static_cast< uint16_t >( Common::ParamModifier::ElementalNoneMpCostPercent ) + static_cast< uint8_t >( m_aspect ) );
      cost *=  m_pSource->getModifier( modifier );

      const bool freecure = getId() == 135 && m_pSource->hasStatusEffect( 155 ) &&
                            traitLevel( *m_pSource, ClassJob::Conjurer ) >= 32;
      const bool overcure = getId() == 131 && m_pSource->hasStatusEffect( 156 ) &&
                            traitLevel( *m_pSource, ClassJob::Conjurer ) >= 44;
      if( freecure ) cost = 0;
      if( overcure ) cost /= 2;
      if( curMp < static_cast< uint32_t >( cost ) )
        return false;

      if( subtractCosts )
      {
        // Medica must be affordable at full price. Only a completed cast rolls the discount.
        if( getId() == 124 && traitLevel( *m_pSource, ClassJob::Conjurer ) >= 16 && Arcanist::roll( 20 ) )
          cost /= 2;
        m_pSource->setMp( curMp - cost );
        if( freecure || overcure ) m_pSource->removeSingleStatusEffectById( freecure ? 155 : 156 );
      }

      return true;
    }

    case Common::ActionPrimaryCostType::StatusEffect:
    {
      if( m_primaryCost == Arcanist::Flow && m_pSource->isPlayer() )
        return Arcanist::spend( *m_pSource, Arcanist::Flow, subtractCosts );
      if( !m_pSource->hasStatusEffect( m_primaryCost ) )
        return false;

      if( subtractCosts )
        m_pSource->removeSingleStatusEffectById( m_primaryCost );

      return true;
    }

    // free casts, likely just pure ogcds
    case Common::ActionPrimaryCostType::None:
    {
      return true;
    }

    default:
      Logger::debug( "Unknown action cost type: {}", static_cast< uint16_t >( m_primaryCostType ) );
      return false;
  }
}

bool Action::Action::secondaryCostCheck( bool subtractCosts )
{
  // todo: these need to be mapped
  return true;
}

bool Action::Action::hasResources()
{
  return primaryCostCheck( false ) && secondaryCostCheck( false );
}

bool Action::Action::consumeResources()
{
  return primaryCostCheck( true ) && secondaryCostCheck( true );
}

bool Action::Action::snapshotAffectedActors( std::vector< Entity::CharaPtr >& actors )
{
  // Sample gaze facing with position so turning away during the telegraph works.
  const auto id = static_cast< uint16_t >( getId() );
  const bool gaze = m_castType == Common::CastType::Cone && ActionShapeLut::validConeEntryExists( id ) &&
                    ActionShapeLut::getConeEntry( id ).gaze;
  for( const auto& actor : m_pSource->getActionTargets( true, m_canTargetDead ) )
  {
    // check for initial target validity based on flags in action exd (pc/enemy/etc.)
    if( !preFilterActor( *actor ) || ( gaze && !actor->getAsChara()->isFacingTarget( *m_pSource, 0.f ) ) )
      continue;

    // Deathly Cadenza leaves a safe pocket under Siren.
    if( id == 1487 && m_pSource->getTerritoryTypeId() == 160 &&
        Common::Util::distance( actor->getPos(), m_pSource->getPos() ) < 5.f )
      continue;

    bool snapshotActor = true;
    for( const auto& filter : m_actorFilters )
    {
      if( !filter->conditionApplies( *actor ) )
      {
        snapshotActor = false;
        break;
      }
    }

    if( snapshotActor )
      actors.push_back( actor->getAsChara() );
  }

  if( auto player = m_pSource->getAsPlayer() )
  {
    Manager::PlayerMgr::sendDebug( *player, "Hit {} actors with {} filters", actors.size(), m_actorFilters.size() );
    for( const auto& actor : actors )
    {
      Manager::PlayerMgr::sendDebug( *player, "hit actor#{}", actor->getId() );
    }
  }

  return !actors.empty();
}

void Action::Action::addActorFilter( World::Util::ActorFilterPtr filter )
{
  m_actorFilters.push_back( std::move( filter ) );
}

bool Action::Action::isAreaAttack() const
{
  return m_pSource->isBattleNpc() && hasCastTime() && !isInterrupted() &&
         m_castType != Common::CastType::SingleTarget && !m_actorFilters.empty() &&
         ( m_canTargetHostile || m_lutEntry.potency > 0 );
}

bool Action::Action::coversPosition( const Common::Vector3& pos ) const
{
  return !m_actorFilters.empty() && std::all_of( m_actorFilters.begin(), m_actorFilters.end(),
    [&]( const auto& pFilter ) { return pFilter->contains( pos ); } );
}

namespace
{
  // Only mechanics explicitly tagged for cover use per-victim visibility.
  // Keep the same filter for damage snapshots and companion hazard previews.
  class TerrainCover final : public World::Util::ActorFilter
  {
    std::shared_ptr< Navi::NaviProvider > m_nav;
    Common::Vector3 m_origin;

  public:
    TerrainCover( std::shared_ptr< Navi::NaviProvider > nav, Common::Vector3 origin ) :
      m_nav( std::move( nav ) ), m_origin( origin ) {}

    bool conditionApplies( Entity::GameObject& actor ) override
    {
      return m_nav->visible( m_origin, actor.getPos(), actor.getId() );
    }

    bool contains( const Common::Vector3& target ) const override
    {
      return m_nav->visible( m_origin, target );
    }
  };

  // The normal Howling Eye's four monoliths aren't part of the static navmesh.
  // Test the segment to the target, so a pillar behind the target gives no cover.
  class MonolithCover final : public World::Util::ActorFilter
  {
    Common::Vector3 m_origin;
    Monoliths m_rocks;

  public:
    MonolithCover( Common::Vector3 origin, const Entity::BNpc& source ) :
      m_origin( origin ), m_rocks( getMonoliths( source ) ) {}

    bool conditionApplies( Entity::GameObject& actor ) override { return contains( actor.getPos() ); }
    bool contains( const Common::Vector3& target ) const override
    {
      const auto dx = target.x - m_origin.x;
      const auto dz = target.z - m_origin.z;
      const auto length2 = dx * dx + dz * dz;
      if( length2 < 0.001f )
        return true;
      for( const auto& rock : m_rocks )
      {
        if( !rock || !rock->isAlive() )
          continue;
        const auto& pillar = rock->getPos();
        const auto x = pillar.x - m_origin.x;
        const auto z = pillar.z - m_origin.z;
        const auto t = ( dx * x + dz * z ) / length2;
        if( t > 0.f && t < 1.f && std::hypot( x - dx * t, z - dz * t ) < 2.f )
          return false;
      }
      return true;
    }
  };
}

void Action::Action::addDefaultActorFilters()
{
  const auto origin = m_castOrigin.value_or( m_pSource->getPos() );
  if( ( getId() == 660 || getId() == 661 || getId() == 667 ) && m_pSource->isBattleNpc() &&
      m_pSource->getAsBNpc()->getBNpcNameId() == 1644 )
    addActorFilter( std::make_shared< MonolithCover >( origin, *m_pSource->getAsBNpc() ) );
  if( auto npc = m_pSource->getAsBNpc(); npc && m_castType != CastType::SingleTarget )
  {
    auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( npc->getTerritoryId() );
    auto instance = zone ? zone->getAsInstanceContent() : nullptr;
    if( instance && zone->getNaviProvider() )
    {
      const auto usesCover = [&]( const auto& fight ) {
        return fight && fight->getPartyInstruction( *npc, getId() ).response == Encounter::PartyResponse::Cover;
      };
      const auto& fights = zone->getEncounters();
      if( usesCover( instance->getControllerEncounter() ) ||
          std::any_of( fights.begin(), fights.end(), [&]( const auto& pair ) { return usesCover( pair.second ); } ) )
        addActorFilter( std::make_shared< TerrainCover >( zone->getNaviProvider(), origin ) );
    }
  }
  auto aim = m_pos;
  const auto distance = std::hypot( aim.x - origin.x, aim.z - origin.z );
  const bool tailDrive = isTailDrive( *m_pSource, getId() );
  const auto heading = ( m_castOrigin || getId() == 650 || tailDrive ) ? m_rot : m_pSource->getRot();
  Common::Vector3 direction{ std::sin( heading ), 0.f, std::cos( heading ) };
  if( !tailDrive && distance > 0.001f )
  {
    direction.x = ( aim.x - origin.x ) / distance;
    direction.z = ( aim.z - origin.z ) / distance;
  }
  else
  {
    aim.x = origin.x + direction.x;
    aim.z = origin.z + direction.z;
  }

  switch( m_castType )
  {
    case Common::CastType::SingleTarget:
    {
      auto filter = std::make_shared< World::Util::ActorFilterSingleTarget >( static_cast< uint32_t >( m_targetId ) );
      addActorFilter( filter );
      break;
    }
    // todo: what is this CastType::Unknown (5)? seems to be another circular aoe?
    case Common::CastType::Unknown:
    case Common::CastType::Circle:
    {
      const auto radius = m_actionData->data().SelectGround ? m_effectRange : m_effectRange + m_pSource->getRadius();
      // Dragon's Voice, Eye of the Storm and Ultimate Terror have a safe center.
      const auto inner = getId() == 1105 ? 8.f : getId() == 664 ? 12.f :
                         getId() == 1894 && m_pSource->getTerritoryTypeId() == 363 ? 5.f : 0.f;
      auto filter = std::make_shared< World::Util::ActorFilterInRange >( m_pos, radius, inner );
      addActorFilter( filter );
      break;
    }
    case Common::CastType::Box:
    {
      // Cauterize starts at the edge of the arena. Its omen spans exactly
      // 48 yalms, independent of the dragon's hitbox.
      const auto length = getId() == 1026 ? m_effectRange : m_effectRange + m_pSource->getRadius();
      auto filter = std::make_shared< World::Util::ActorFilterBox >( origin, direction, m_effectWidth, length );
      addActorFilter( filter );
      break;
    }
    case Common::CastType::Cone:
    {
      // Both Clearouts spare players inside the limb's hitbox.
      if( ( getId() == 2210 || getId() == 2218 ) && m_pSource->getTerritoryTypeId() == 361 )
      {
        addActorFilter( std::make_shared< World::Util::ActorFilterInRange >( origin, m_effectRange, m_pSource->getRadius() ) );
        break;
      }
      // todo: account for Caster radius and Target radius
      ConeEntry shapeEntry = { -0.7853982f, 0.7853982f };
      if( ActionShapeLut::validConeEntryExists( static_cast< uint16_t >( getId() ) ) )
      {
        shapeEntry = ActionShapeLut::getConeEntry( static_cast< uint16_t >( getId() ) );
      }

      auto p1 = m_castOrigin.value_or( m_pSource->getPos() );
      auto p2 = m_pos;
      Logger::debug( "Action#{} Range:{} EffectRange:{} EffectWidth:{} SrcPos:({},{},{}) Pos:({},{},{}) ", m_id, m_range, m_effectRange, m_effectWidth, p1.x, p1.y, p1.z, p2.x, p2.y, p2.z );

      auto rangeFilter = std::make_shared< World::Util::ActorFilterInRange >( m_castOrigin.value_or( m_pSource->getPos() ), m_effectRange + m_pSource->getRadius() );
      addActorFilter( rangeFilter );
      auto coneFilter = std::make_shared< World::Util::ActorFilterCone >( origin, aim, shapeEntry.startAngle, shapeEntry.endAngle );
      addActorFilter( coneFilter );
      break;
    }
    // Type 6 uses a fixed effect radius without adding the caster hitbox
    // (Creeping Darkness, Verge Pulse and Aerial Blast).
    case Common::CastType::Unknown2:
    case Common::CastType::PersistentArea:
    {
      // Dragon's Voice has the same safe center as its earlier variant.
      const auto inner = getId() == 1442 ? 8.f : 0.f;
      auto filter = std::make_shared< World::Util::ActorFilterInRange >( m_pos, m_effectRange, inner );
      addActorFilter( filter );
      break;
    }

    default:
    {
      Logger::error( "[{}] Action#{} has CastType#{} but that cast type is unhandled. Cancelling cast.",
                     m_pSource->getId(), getId(), static_cast< uint8_t >( m_castType ) );

      interrupt();
    }
  }
}

bool Action::Action::preFilterActor( Entity::GameObject& actor ) const
{
  const auto kind = actor.getObjKind();
  if( kind != ObjKind::BattleNpc && kind != ObjKind::Player )
    return false;

  auto pChara = actor.getAsChara();
  auto pSrc = m_pSource->getAsChara();
  if( pSrc->getTerritoryTypeId() == 371 )
  {
    if( getId() == 3103 && pSrc->isBattleNpc() && actor.isPlayer() )
    {
      auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( pSrc->getTerritoryId() );
      auto fight = zone ? zone->getEncounter( "Fenrir" ) : nullptr;
      if( fight && fight->behindIcicle( actor.getPos() ) )
        return false;
    }
    if( actor.isBattleNpc() )
    {
      auto base = actor.getAsBNpc()->getBNpcBaseId();
      // Aimed strikes launch snowballs. Party splash must not consume them.
      if( base == 3341 && ( actor.getId() != m_targetId || !pSrc->isPlayer() ) )
        return false;
      if( ( base == 3340 || base == 3341 ) && OfflineParty::isCompanion( pSrc->getId() ) )
        return false;
    }
  }
  if( pSrc->getTerritoryTypeId() == 365 && pSrc->isBattleNpc() && actor.isBattleNpc() &&
      pSrc->getAsBNpc()->getBNpcBaseId() == 3000 )
  {
    // The encounter resolves fixed damage against the four knights.
    const auto base = actor.getAsBNpc()->getBNpcBaseId();
    if( base >= 3003 && base <= 3006 )
      return false;
  }
  if( pSrc->getTerritoryTypeId() == 373 && actor.isBattleNpc() )
  {
    const auto base = actor.getAsBNpc()->getBNpcBaseId();
    // Companion splash would detonate the Best Men while stacking for Rotting Arrow.
    if( base == 3048 && OfflineParty::isCompanion( pSrc->getId() ) )
      return false;
    // The captive takes fixed NPC damage in the encounter, once per impact.
    if( base == 3054 && ( getId() == 2397 || getId() == 2399 || getId() == 2400 ) )
      return false;
  }
  // Only the mammet's barrier negates Pyracmon's room-wide swing.
  if( getId() == 2075 && pSrc->getTerritoryTypeId() == 360 )
    if( auto wall = pChara->getStatusEffectById( 169 ) )
      if( auto caster = wall->getSrcActor(); caster && caster->isBattleNpc() && caster->getAsBNpc()->getLayoutId() == 4620352 )
        return false;
  // Level 5 Petrify checks the synced level when the cone resolves.
  if( getId() == 514 && pSrc->isBattleNpc() && pChara->getEffectiveLevel() % 5 != 0 )
    return false;
  // resolveMonoliths applies the pillar damage after cover is sampled.
  // Exclude pillars here to avoid a second hit from ordinary queued damage.
  if( kind == ObjKind::BattleNpc && actor.getTerritoryTypeId() == 208 )
  {
    const auto layout = actor.getAsBNpc()->getLayoutId();
    if( layout >= 4246138 && layout <= 4246141 )
      return false;
  }
  // A battle companion shares its owner's engagements. Its cones must
  // not pull nearby neutral monsters, and Medica only heals the party.
  if( auto bird = pSrc->getAsBNpc(); bird && bird->getBuddyOwner() )
  {
    auto owner = bird->getBuddyOwner();
    if( !pChara->isAlive() || !pSrc->canResolveAction( *pChara ) )
      return false;
    if( m_lutEntry.targetFilter == Common::TargetFilter::Allies )
      return pChara == pSrc || pChara == owner || ( actor.isPlayer() && owner->getPartyId() &&
             actor.getAsPlayer()->getPartyId() == owner->getPartyId() );
    auto enemy = pChara->getAsBNpc();
    const bool ordered = owner->summon().actorId() == bird->getId() &&
                         ( pChara->getId() == m_targetId || ( m_targetId == bird->getId() && pChara->getId() == bird->getTargetId() ) ) &&
                         owner->isHostile( *pChara );
    if( !enemy || enemy->hasFlag( Entity::Invisible | Entity::Untargetable ) )
      return false;
    // Virtual players assist the leader before they earn individual enmity.
    // Their action targets already exclude unrelated pulls and neutral mobs.
    if( OfflineParty::isCompanion( owner->getId() ) )
    {
      if( !owner->isHostile( *enemy ) || owner->lookupTargetById( enemy->getId() ) != enemy )
        return false;
    }
    else if( !ordered && !owner->hateListHasEntry( *enemy ) )
      return false;
  }
  if( actor.isPlayer() && pSrc->isBattleNpc() && pSrc->getTerritoryTypeId() == 361 &&
      ( getId() == 2236 || getId() == 2235 ) && pChara->hasStatusEffect( 486 ) )
    return false;
  if( actor.isPlayer() && pSrc->isBattleNpc() && pSrc->getTerritoryTypeId() == 363 &&
      ( pChara->hasStatusEffect( 468 ) || pChara->hasStatusEffect( 421 ) ) )
    return false;
  // The gaol absorbs Titan's attacks, including Landslide's knockback.
  if( actor.isPlayer() && pSrc->isBattleNpc() && pSrc->getAsBNpc()->getBNpcNameId() == 1801 &&
      pChara->hasStatusEffect( 292 ) )
    return false;
  if( m_castType == Common::CastType::SingleTarget && m_pSource->isPlayer() )
  {
    if( m_pTarget && pChara != m_pTarget )
      return false;
    return m_canTargetDead ? m_pTarget && !pChara->isAlive() : pChara->isAlive();
  }

  // todo: is this correct?
  auto pEncounterFilter = std::make_shared< World::AI::SameEncounterFilter >();
  if( !pEncounterFilter->isApplicable( pSrc, pChara ) )
    return false;

  bool actorApplicable = false;
  if( getId() == 3585 && pSrc->isPlayer() )
  {
    auto member = pChara->getAsPlayer();
    return member && member->isAlive() && member->getPartyId() &&
           member->getPartyId() == pSrc->getAsPlayer()->getPartyId() && pSrc->canResolveAction( *member );
  }
  if( getId() == 3571 && pSrc->isPlayer() )
  {
    if( !pChara->isAlive() || !pSrc->canResolveAction( *pChara ) )
      return false;
    if( auto member = pChara->getAsPlayer() )
      return pChara == pSrc || ( member->getPartyId() && member->getPartyId() == pSrc->getAsPlayer()->getPartyId() );
    return pSrc->isHostile( *pChara );
  }
  switch( m_lutEntry.targetFilter )
  {
    case Common::TargetFilter::All:
    {
      actorApplicable = true;
      break;
    }
    case Common::TargetFilter::Players:
    {
      // todo: should pets fall under TargetFilter::Players or Allies?
      actorApplicable = kind == ObjKind::Player;
      break;
    }
    case Common::TargetFilter::Allies:
    {
      if( kind == ObjKind::Player )
        actorApplicable = true;
      else if( kind == ObjKind::BattleNpc && pChara->getAsBNpc()->getEnemyType() == 0 )
        actorApplicable = true;
      break;
    }
    case Common::TargetFilter::Party:
    {
      auto caster = m_pSource->getAsPlayer();
      auto member = pChara->getAsPlayer();
      if( !caster || !member || !member->isAlive() ||
          ( member != caster && ( !caster->getPartyId() || caster->getPartyId() != member->getPartyId() ) ) ||
          !caster->canResolveAction( *member ) )
        return false;
      // Area buffs select the caster in the client. The party filter determines recipients.
      if( !m_lutEntry.statuses.target.empty() )
        return getId() != 191 || !member->isInCombat();
      actorApplicable = true;
      break;
    }
    case Common::TargetFilter::Enemies:
    {
      actorApplicable = kind == ObjKind::BattleNpc && pChara->getAsBNpc()->getEnemyType() != 0;
      break;
    }
  }
  
  if( pChara->isAlive() && ( m_lutEntry.curePotency > 0 || m_canTargetFriendly ) && m_pSource->isFriendly( *pChara ) )
    return actorApplicable;

  if( pChara->isAlive() && ( m_lutEntry.potency > 0 || m_canTargetHostile ) && m_pSource->isHostile( *pChara ) )
    return actorApplicable;

  return false;
}

std::vector< Entity::CharaPtr >& Action::Action::getHitCharas()
{
  return m_hitActors;
}

Entity::CharaPtr Action::Action::getHitChara()
{
  if( !m_hitActors.empty() )
    return m_hitActors.at( 0 );
  return nullptr;
}

Action::ActionResultBuilderPtr Action::Action::getActionResultBuilder()
{
  return m_actionResultBuilder;
}

uint8_t Action::Action::getActionKind() const
{
  return m_actionKind;
}

void Action::Action::setActionKind( uint8_t actionKind )
{
  m_actionKind = actionKind;
}

uint64_t Action::Action::getCastTimeRest() const
{
  return m_castTimeRestMs;
}

void Action::Action::enableGenericHandler()
{
  m_enableGenericHandler = true;
}
