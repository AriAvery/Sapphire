#include "EnemySkills.h"
#include "DungeonHazard.h"
#include "Manager/TerritoryMgr.h"
#include "Territory/InstanceContent.h"
#include <Util/UtilMath.h>

#include <algorithm>
#include <fstream>
#include <map>
#include <tuple>
#include <stdexcept>
#include <nlohmann/json.hpp>
#include <Exd/ExdData.h>
#include <Logging/Logger.h>
#include "Actor/BNpc.h"
#include "Actor/Chara.h"
#include "Action/ActionLutData.h"
#include "Action/Action.h"
#include "Encounter/Encounter.h"
#include "Manager/ActionMgr.h"
#include "Navi/NaviProvider.h"
#include "Territory/Territory.h"

namespace Sapphire::World::AI
{
  namespace
  {
    using Key = std::tuple< uint32_t, uint32_t, uint32_t, uint32_t >;
    struct Profile
    {
      uint32_t low, high;
      std::vector< EnemySkill > skills;
      uint32_t autoAttackId{}, combatRange{};
      bool stationary{};
    };
    using Catalogue = std::map< Key, std::vector< Profile > >;
    Catalogue catalogue;
    std::map< uint32_t, Action::ActionEntry > skillEffects, questEffects;
    std::map< Key, DungeonHazard > hazards;

    uint32_t number( const nlohmann::json& j, uint32_t low, uint32_t high )
    {
      if( !j.is_number_integer() || j < low || j > high )
        throw std::invalid_argument( "Enemy skill value out of range: " + j.dump() );
      return j.get< uint32_t >();
    }

    bool ordinarySpawn( Entity::BNpc& actor )
    {
      const auto info = actor.getInstanceObjectInfo();
      // Stone Vigil's window sprites are normal combatants after the range trigger publishes them.
      const bool windowSprite = actor.getTerritoryTypeId() == 168 && actor.getBNpcBaseId() == 1465;
      return actor.getLayoutId() && info && ( info->Nonpop != 1 || windowSprite ) && !info->FateLayoutLabelId &&
             !actor.getFateId() && !actor.getDirectorId() && !actor.getTriggerOwnerId() &&
             !actor.getBoundEncounterId() && actor.getEnemyType() && actor.getBNpcType() == Common::BNpcType::Enemy;
    }

    Entity::BNpcPtr castrumCureTarget( Entity::BNpc& actor, Sapphire::Territory& zone, float range )
    {
      auto nav = zone.getNaviProvider();
      auto threats = actor.getHateList();
      Entity::BNpcPtr wounded;
      for( const auto& object : actor.getInRangeActors( true ) )
      {
        auto ally = object->getAsBNpc();
        if( !ally || !ally->isAlive() || ally->getHp() >= ally->getMaxHp() ||
            !ordinarySpawn( *ally ) || ally->hasFlag( Entity::PassiveObject ) ||
            ally->getTerritoryId() != actor.getTerritoryId() )
          continue;
        if( ally.get() != &actor &&
            ( !actor.isFriendly( *ally ) || ally->getState() != Entity::BNpcState::Combat ||
              std::none_of( threats.begin(), threats.end(), [&]( const auto& enemy ) {
                return enemy && ally->hateListHasActor( enemy );
              } ) ) )
          continue;
        if( Common::Util::distance( actor.getPos(), ally->getPos() ) > range + actor.getRadius() + ally->getRadius() ||
            ( nav && !nav->visible( actor.getPos(), ally->getPos(), ally->getId() ) ) )
          continue;
        if( !wounded || ally->getHpPercent() < wounded->getHpPercent() ||
            ( ally->getHpPercent() == wounded->getHpPercent() && ally->getId() < wounded->getId() ) )
          wounded = ally;
      }
      return wounded;
    }

    const Profile* findProfile( uint32_t territory, uint32_t name, uint32_t base, uint32_t layout, uint8_t level )
    {
      for( auto id : { layout, 0u } )
      {
        auto it = catalogue.find( { territory, name, base, id } );
        if( it == catalogue.end() )
          continue;
        for( const auto& profile : it->second )
          if( level >= profile.low && level <= profile.high )
            return &profile;
      }
      return nullptr;
    }

    uint32_t effectKey( const std::string& key )
    {
      // Effect keys are plain positive action IDs, so signs, padding and other junk are rejected.
      if( key.empty() || key.front() == '0' || key.size() > 5 ||
          !std::all_of( key.begin(), key.end(), []( unsigned char c ) { return c >= '0' && c <= '9'; } ) )
        throw std::invalid_argument( "Invalid enemy skill effect key " + key );
      const auto id = std::stoul( key );
      if( id < 1 || id > UINT16_MAX )
        throw std::invalid_argument( "Enemy skill effect key out of range " + key );
      return static_cast< uint32_t >( id );
    }

    Action::ActionEntry effects( const nlohmann::json& data )
    {
      Action::ActionEntry e{};
      e.aggroModifier = 1.f;
      e.targetFilter = Common::TargetFilter::All;
      e.potency = static_cast< uint16_t >( number( data.at( "potency" ), 0, 1000 ) );
      e.curePotency = static_cast< uint16_t >( number( data.value( "curePotency", 0 ), 0, 1000 ) );
      e.drawIn = data.value( "drawIn", false );
      e.drain = data.value( "drain", false );
      e.selfDestruct = data.value( "selfDestruct", false );
      for( const auto& status : data.value( "statuses", nlohmann::json::array() ) )
      {
        const auto id = number( status.at( "id" ), 1, UINT16_MAX );
        // Stoneskin lasts for up to 30 minutes unless its barrier breaks first.
        number( status.at( "duration" ), 1, id == 151 ? 1800000 : 120000 );
        if( !Common::Service< Data::ExdData >::ref().getRow< Excel::Status >( id ) )
          throw std::invalid_argument( "Unknown enemy status " + std::to_string( id ) );
        Action::StatusEntry entry{};
        Action::from_json( status, entry );
        entry.statusRefreshPolicy = 0x11;
        using Flag = Common::StatusEffectFlag;
        // Recipient and category are independent for NPCs protecting an ally.
        const bool caster = status.value( "caster", false );
        const bool buff = caster || status.value( "ally", false );
        entry.flag = static_cast< uint32_t >( buff ? Flag::BuffCategory : Flag::DebuffCategory ) |
                     static_cast< uint32_t >( Flag::RemoveOnDeath );
        if( status.value( "dispel", false ) )
          entry.flag |= static_cast< uint32_t >( Flag::CanDispel );
        if( status.value( "lock", false ) )
          entry.flag |= static_cast< uint32_t >( Flag::LockActions ) | static_cast< uint32_t >( Flag::LockControl ) |
                        static_cast< uint32_t >( Flag::LockMovement );
        ( caster ? e.statuses.caster : e.statuses.target ).push_back( entry );
      }
      if( !e.isValid() || ( e.drain && !e.potency ) )
        throw std::invalid_argument( "Missing enemy skill effect" );
      return e;
    }
  }

  DungeonHazard DungeonHazard::find( uint32_t territory, uint32_t name, uint32_t base )
  {
    auto it = hazards.find( { territory, name, base, 0 } );
    return it == hazards.end() ? DungeonHazard{} : it->second;
  }

  bool DungeonHazard::ready( uint64_t now, bool inRange )
  {
    if( now < deadline )
      return false;
    if( !armed )
    {
      if( !inRange )
        return false;
      if( fuseMs )
      {
        armed = true;
        deadline = now + fuseMs;
        return false;
      }
    }
    armed = false;
    deadline = singleUse() ? UINT64_MAX : now + cooldownMs;
    return true;
  }

  void DungeonHazard::update( Entity::BNpc& actor, uint64_t now )
  {
    if( now < deadline || !actor.isAlive() || actor.getCurrentAction() )
      return;
    auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( actor.getTerritoryId() );
    auto instance = zone ? zone->getAsInstanceContent() : nullptr;
    if( !instance || instance->getState() != InstanceContentState::DutyInProgress )
      return;

    // Once triggered, let the party move clear before the damage snapshot.
    bool nearby = false;
    if( !armed )
    {
      for( const auto& target : actor.getActionTargets() )
      {
        if( target->isPlayer() && target->getAsChara()->isAlive() &&
            target->getBoundEncounterId() == actor.getBoundEncounterId() &&
            Common::Util::distance( actor.getPos(), target->getPos() ) <= triggerRange )
        {
          nearby = true;
          break;
        }
      }
    }
    const bool followup = armed;
    if( !ready( now, nearby ) )
      return;
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    if( !actions.handleTargetedAction( actor, actionId, actor.getId(), 0, potency ) )
    {
      deadline = now + 1000;
      armed = singleUse();
      return;
    }
    // Pharos crystals detonate twice at the same spot, then give the party time to pass.
    if( actionId == 1669 && actor.getTerritoryTypeId() == 160 && !followup )
    {
      armed = true;
      deadline = now + 1100;
    }
    if( singleUse() )
      actor.takeDamage( actor.getHp(), false );
  }

  void EnemySkills::load()
  {
    std::ifstream input( "data/enemySkills.json" );
    const auto json = nlohmann::json::parse( input );
    Catalogue checked;
    decltype( skillEffects ) checkedEffects, checkedQuest;
    // Solo and field variants can share an ID but have different damage scales.
    auto loadEffects = []( const nlohmann::json& entries, auto& dest ) {
      for( const auto& [ key, data ] : entries.items() )
      {
        const auto id = effectKey( key );
        auto [ it, inserted ] = dest.try_emplace( id );
        if( !inserted )
          throw std::invalid_argument( "Duplicate enemy skill effect " + std::to_string( id ) );
        if( !Common::Service< Data::ExdData >::ref().getRow< Excel::Action >( id ) )
          throw std::invalid_argument( "Unknown enemy skill effect action " + std::to_string( id ) );
        it->second = effects( data );
      }
    };
    loadEffects( json.at( "effects" ), checkedEffects );
    if( json.contains( "questEffects" ) )
      loadEffects( json.at( "questEffects" ), checkedQuest );
    for( const auto& row : json.at( "profiles" ) )
    {
      const auto territory = number( row.at( "territory" ), 1, UINT16_MAX );
      const auto name = number( row.at( "nameId" ), 1, UINT32_MAX );
      const auto base = number( row.at( "baseId" ), 1, UINT32_MAX );
      const auto layout = row.contains( "layoutId" ) ? number( row.at( "layoutId" ), 1, UINT32_MAX ) : 0u;
      auto& profiles = checked[ { territory, name, base, layout } ];
      Profile profile{ number( row.at( "minLevel" ), 1, 255 ), number( row.at( "maxLevel" ), 1, 255 ), {} };
      if( profile.low > profile.high || std::any_of( profiles.begin(), profiles.end(), [&]( const auto& p ) {
            return p.low <= profile.high && p.high >= profile.low;
          } ) )
        throw std::invalid_argument( "Invalid or overlapping level bands for " + row.dump() );
      for( const auto& rule : row.at( "skills" ) )
      {
        EnemySkill s;
        s.id = number( rule.at( "actionId" ), 1, UINT16_MAX );
        auto sheet = Common::Service< Data::ExdData >::ref().getRow< Excel::Action >( s.id );
        if( !sheet || std::any_of( profile.skills.begin(), profile.skills.end(), [&]( const auto& v ) { return v.id == s.id; } ) )
          throw std::invalid_argument( "Unknown or duplicate enemy action " + std::to_string( s.id ) );
        const auto& action = sheet->data();
        s.castMs = action.CastTime * 100u;
        s.cooldownMs = std::max( number( rule.at( "cooldownMs" ), 1000, 600000 ), action.RecastTime * 100u );
        s.delayMs = number( rule.at( "initialDelayMs" ), 0, 600000 );
        s.minHp = static_cast< uint8_t >( number( rule.value( "hpMin", 0 ), 0, 100 ) );
        s.maxHp = static_cast< uint8_t >( number( rule.value( "hpMax", 100 ), s.minHp, 100 ) );
        s.range = static_cast< float >( number( rule.at( "range" ), 1, 50 ) );
        s.minRange = static_cast< float >( number( rule.value( "minRange", 0 ), 0, static_cast< uint32_t >( s.range ) - 1 ) );
        s.effects = checkedEffects.at( s.id );
        s.once = rule.value( "once", false );
        s.self = action.SelectMyself && !action.SelectEnemy && !action.SelectGround;
        if( ( !s.self && !action.SelectEnemy && !action.SelectGround ) ||
            ( s.effects.curePotency && ( !s.self || s.effects.potency ) ) ||
            ( s.effects.drawIn && ( !action.SelectEnemy || action.EffectType != static_cast< uint8_t >( Common::CastType::SingleTarget ) ) ) ||
            ( s.effects.selfDestruct && ( !s.once || !s.castMs ) ) )
          throw std::invalid_argument( "Invalid enemy targeting or suicide rule " + rule.dump() );
        profile.skills.push_back( std::move( s ) );
      }
      if( row.contains( "autoAttackId" ) || row.contains( "combatRange" ) || row.contains( "stationary" ) )
      {
        profile.autoAttackId = number( row.at( "autoAttackId" ), 0, UINT16_MAX );
        profile.combatRange = number( row.at( "combatRange" ), 1, 50 );
        profile.stationary = row.value( "stationary", false );
        if( profile.autoAttackId )
        {
          const auto attack = Common::Service< Data::ExdData >::ref().getRow< Excel::Action >( profile.autoAttackId );
          if( !attack || !attack->data().SelectEnemy || attack->data().CastTime ||
              attack->data().SelectRange < static_cast< int >( profile.combatRange ) ||
              !Action::ActionLut::validEntryExists( static_cast< uint16_t >( profile.autoAttackId ) ) )
            throw std::invalid_argument( "Invalid enemy auto-attack " + row.dump() );
        }
      }
      if( profile.skills.empty() && !profile.autoAttackId )
        throw std::invalid_argument( "Empty enemy skill profile" );
      profiles.push_back( std::move( profile ) );
    }
    decltype( hazards ) checkedHazards;
    for( const auto& row : json.at( "hazards" ) )
    {
      const Key key{ number( row.at( "territory" ), 1, UINT16_MAX ), number( row.at( "nameId" ), 1, UINT32_MAX ),
                     number( row.at( "baseId" ), 1, UINT32_MAX ), 0 };
      DungeonHazard rule{};
      rule.actionId = static_cast< uint16_t >( number( row.at( "actionId" ), 1, UINT16_MAX ) );
      rule.triggerRange = static_cast< uint16_t >( number( row.at( "triggerRange" ), 1, 50 ) );
      rule.potency = static_cast< uint16_t >( number( row.at( "potency" ), 1, 1000 ) );
      rule.fuseMs = number( row.value( "fuseMs", 0 ), 0, 30000 );
      rule.cooldownMs = number( row.at( "cooldownMs" ), 0, 600000 );
      auto action = Common::Service< Data::ExdData >::ref().getRow< Excel::Action >( rule.actionId );
      if( !action || !action->data().SelectMyself || !action->data().EffectRange ||
          ( rule.singleUse() ? action->data().CastTime != 0 :
            rule.cooldownMs < std::max( 1000u, action->data().RecastTime * 100u ) ) ||
          checked.count( key ) || !checkedHazards.emplace( key, rule ).second )
        throw std::invalid_argument( "Invalid or duplicate dungeon hazard " + row.dump() );
    }
    hazards.swap( checkedHazards );
    catalogue.swap( checked );
    skillEffects.swap( checkedEffects );
    questEffects.swap( checkedQuest );
    Logger::info( "Loaded {} ordinary enemy skill profiles", catalogue.size() );
  }

  const Action::ActionEntry* EnemySkills::catalogueEffect( uint32_t actionId, bool quest )
  {
    if( quest )
      if( const auto it = questEffects.find( actionId ); it != questEffects.end() )
        return &it->second;
    auto it = skillEffects.find( actionId );
    return it != skillEffects.end() ? &it->second : nullptr;
  }

  void EnemySkills::disengage()
  {
    if( auto cast = m_cast.lock(); cast && !cast->isInterrupted() &&
        cast->getSourceChara()->getCurrentAction() == cast )
      cast->setInterrupted( Common::ActionInterruptType::RegularInterrupt );
    *this = {};
  }

  void EnemySkills::begin( uint32_t territory, uint32_t name, uint32_t base, uint32_t layout, uint8_t level )
  {
    disengage();
    if( auto profile = findProfile( territory, name, base, layout, level ); profile && !profile->skills.empty() )
      m_rules = &profile->skills;
  }

  void EnemySkills::configureSpawn( Entity::BNpc& actor )
  {
    if( !ordinarySpawn( actor ) )
      return;
    auto profile = findProfile( actor.getTerritoryTypeId(), actor.getBNpcNameId(), actor.getBNpcBaseId(),
                                actor.getLayoutId(), actor.getLevel() );
    if( !profile || !profile->combatRange )
      return;
    // A zero attack ID suppresses melee swings without disabling scheduled casts.
    actor.setCombatProfile( profile->autoAttackId, static_cast< float >( profile->combatRange ) );
    if( profile->stationary )
      actor.setFlag( Entity::Immobile | Entity::NoRoam );
  }

  const EnemySkill* EnemySkills::ready( uint64_t now, float hp, float distance, bool woundedAllyInRange )
  {
    if( !m_rules || now < m_nextCheck )
      return nullptr;
    if( m_due.empty() )
      for( const auto& rule : *m_rules )
        m_due.push_back( now + rule.delayMs );

    m_nextCheck = now + 250;
    // Prefer the longest overdue eligible skill. Keep profile order on
    // ties, so a short recast cannot starve the rest of the rotation.
    size_t selected = m_rules->size();
    for( size_t i = 0; i < m_rules->size(); ++i )
    {
      const auto& s = ( *m_rules )[ i ];
      if( now < m_due[ i ] || hp < s.minHp || hp > s.maxHp )
        continue;
      // An allied Cure has already been range-checked against its recipient.
      if( !( s.effects.curePotency && woundedAllyInRange ) &&
          ( distance < s.minRange || distance > s.range || ( s.effects.curePotency && hp >= 100.f ) ) )
        continue;
      if( selected == m_rules->size() || m_due[ i ] < m_due[ selected ] )
        selected = i;
    }
    return selected == m_rules->size() ? nullptr : &( *m_rules )[ selected ];
  }

  void EnemySkills::recordCast( const EnemySkill& skill, uint64_t now )
  {
    if( !m_rules || m_due.empty() )
      return;
    auto it = std::find_if( m_rules->begin(), m_rules->end(), [&]( const auto& rule ) { return &rule == &skill; } );
    if( it == m_rules->end() )
      return;
    m_due[ it - m_rules->begin() ] = skill.once ? UINT64_MAX : now + skill.cooldownMs;
    m_nextCheck = now + skill.castMs + 2000;
  }

  bool EnemySkills::update( Entity::BNpc& actor, Entity::Chara& target, Sapphire::Territory& zone,
                            uint64_t now, float distance )
  {
    if( !m_rules || now < m_nextCheck )
      return false;
    Entity::BNpcPtr cureTarget;
    if( actor.getTerritoryTypeId() == 217 && actor.getBNpcBaseId() == 1871 && actor.getBNpcNameId() == 2111 )
      for( size_t i = 0; i < m_due.size(); ++i )
        if( ( *m_rules )[ i ].id == 120 && now >= m_due[ i ] )
          cureTarget = castrumCureTarget( actor, zone, ( *m_rules )[ i ].range );

    const auto* skill = ready( now, actor.getHpPercent(),
                               std::max( 0.f, distance - target.getRadius() - actor.getRadius() ), !!cureTarget );
    if( !skill )
      return false;
    const bool medicusCure = cureTarget && skill->id == 120;

    auto blocked = [&]( const char* reason ) {
      if( reason != m_lastBlock )
        Logger::debug( "Enemy {} layout {} skipped action {}: {}", actor.getId(), actor.getLayoutId(), skill->id, reason );
      m_lastBlock = reason;
      return false;
    };
    if( !ordinarySpawn( actor ) )
      return blocked( "special spawn" );
    if( !actor.isAlive() || !actor.isHostile( target ) || !actor.canResolveAction( target ) ||
        target.getBoundEncounterId() != actor.getBoundEncounterId() ||
        !actor.lookupTargetById( target.getId() ) ||
        actor.hasFlag( Entity::Untargetable | Entity::Invisible | Entity::AutoAttackDisabled | Entity::TurningDisabled ) ||
        actor.hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) ||
        ( !actor.getCanSwapTarget() && actor.getTargetId() != target.getId() ) )
      return blocked( "actor or target unavailable" );
    for( const auto& [ id, fight ] : zone.getEncounters() )
      if( fight && fight->controlsSkills( actor ) )
        return blocked( "encounter" );
    if( auto instance = zone.getAsInstanceContent() )
      if( auto controller = instance->getControllerEncounter(); controller && controller->controlsSkills( actor ) )
        return blocked( "controller" );

    auto nav = zone.getNaviProvider();
    Entity::Chara& actionTarget = medicusCure ? static_cast< Entity::Chara& >( *cureTarget ) : target;
    if( nav && !nav->visible( actor.getPos(), actionTarget.getPos(), actionTarget.getId() ) )
      return blocked( "line of sight" );

    actor.face( actionTarget.getPos() );
    actor.sendPositionUpdate( now );
    // Action::init snapshots the selected victim's ground position for NPC ground spells.
    const auto targetId = medicusCure ? cureTarget->getId() : skill->self ? actor.getId() : target.getId();
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    if( !actions.handleTargetedAction( actor, skill->id, targetId, 0, 0, &skill->effects ) )
    {
      m_nextCheck = now + 1000;
      return blocked( "action rejected" );
    }
    if( skill->castMs && nav && actor.getAgentId() != -1 && actor.getNaviIsPathing() )
    {
      nav->resetMoveTarget( actor.getAgentId() );
      actor.setNaviIsPathing( false );
    }
    m_cast = actor.getCurrentAction();
    m_lastBlock = nullptr;
    recordCast( *skill, now );
    Logger::debug( "Enemy {} layout {} used action {} on {}", actor.getId(), actor.getLayoutId(), skill->id, targetId );
    return true;
  }
}
