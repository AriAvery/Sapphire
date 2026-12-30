#include "Encounter.h"
#include "QuestNpcMovement.h"
#include "Territory/Dungeon.h"
#include <Navi/NavPolicy.h>
#include <Navi/NaviProvider.h>

#include "TimelinePack.h"
#include "Timepoint.h"
#include "Manager/ActionMgr.h"
#include <Network/CommonActorControl.h>
#include "Network/Util/PacketUtil.h"
#include "StatusEffect/StatusEffect.h"
#include "Action/Action.h"
#include "Action/ActionResultBuilder.h"
#include "Actor/BNpc.h"
#include "Actor/EventObject.h"
#include "Actor/GameObject.h"
#include "Actor/Player.h"
#include "xiv_offline/DungeonBossExp.h"
#include "xiv_offline/OfflineParty.h"

#include "AI/Controller/Controller.h"
#include "AI/EnemySkills.h"

#include "Logging/Logger.h"
#include <Exd/ExdData.h>
#include <Random/RNGMgr.h>

#include "Manager/PlayerMgr.h"
#include "Manager/TerritoryMgr.h"

#include "Util/UtilMath.h"
#include "Util/Util.h"

#include <nlohmann/json.hpp>
#include <spdlog/fmt/fmt.h>

#include <string>
#include <fstream>
#include <cmath>
#include <filesystem>
#include <limits>
#include <utility>

namespace Sapphire::World::Encounter
{
  // Choose from the combatants, including player actors that do not occupy a territory cell.
  template< typename Predicate >
  static Entity::CharaPtr randomParticipant( Entity::BNpc& source, Predicate eligible )
  {
    auto candidates = source.getHateList();
    candidates.erase( std::remove_if( candidates.begin(), candidates.end(), [ & ]( const auto& pActor ) {
      return !pActor || !pActor->isPlayer() || !pActor->isAlive() ||
             pActor->getTerritoryId() != source.getTerritoryId() || !eligible( pActor );
    } ), candidates.end() );
    if( candidates.empty() )
      return nullptr;

    auto& rng = Common::Service< Common::Random::RNGMgr >::ref();
    return candidates[ rng.getRandGenerator< size_t >( 0, candidates.size() - 1 ).next() ];
  }

  Encounter::Encounter( TerritoryPtr pInstance, Event::DirectorPtr pDirector,
                        EncounterDefinition definition ) :
    m_position( definition.position ),
    m_status( EncounterStatus::UNINITIALIZED ),
    m_pDirector( pDirector ),
    m_pTeri( pInstance ),
    m_definition( std::move( definition ) )
  {
    m_id = m_pTeri->getNextEncounterId();
  }

  Encounter::~Encounter()
  {
    unbindActors();
    removeBNpcs( true );
    removePlayers();
    removeEObjs();
  }

  uint32_t Encounter::getId() const
  {
    return m_id;
  }

  void Encounter::init()
  {
    if( !m_bnpcs.empty() )
      return;

    m_pTimeline = TimelinePack::createTimelinePack( m_definition.timeline );
    if( !m_pTimeline )
      throw std::runtime_error( "Missing timeline " + m_definition.timeline );
    m_pTimeline->setEncounter( shared_from_this() );
    m_nextWave = 0;
    m_odinNextAt = 0;
    clearOdinMarkers();
    m_nextSwitch = 0;
    m_staggerUntil.clear();
    m_partRegenerated = false;
    m_completedWaves = 0;
    m_pendingRadius = 0.f;
    m_arenaRadius = 0.f;
    m_landingAt = 0;
    m_jump = {};
    m_partFlags = 0;
    m_prisonLayout = 0;
    m_waveDeadline = 0;
    m_nextConsume = 0;
    m_consumingLayout = m_consumedName = 0;
    m_consumeCast.reset();
    m_nextActionUpdate = 0;
    m_ledgeStart = 0;
    m_ash = {};
    m_bray = {};
    m_halatali = {};
    m_amdaporCast.reset();
    m_pharos = {};
    m_selfDestructs.clear();
    m_detonationTime = 0;
    m_detonationCast.reset();
    m_deviceActive = false;
    m_status = EncounterStatus::IDLE;
    m_startTime = 0;
    m_duration = m_definition.duration;
    m_position = m_definition.position;
    m_lastTick = 0;
    m_lockoutTime = 0;
    m_failTime = 0;
    m_finishTime = 0;
    m_placeName = m_definition.placeName;
    m_lastRangeTick = 0;

    if( !m_definition.shapeFileName.empty() )
    {
      if( !loadEncounterShape( m_definition.shapeFileName ) )
      {
        m_status = EncounterStatus::UNINITIALIZED;
        Logger::error( "Encounter::init failed to load encounter shape at {}", m_definition.shapeFileName );
        return;
      }
    }

    for( const auto& [ alias, name ] : m_definition.objectBindings )
    {
      auto pObject = m_pTeri->getEObjByName( name );
      if( !pObject )
        throw std::runtime_error( m_definition.key + " cannot bind instance object " + name );
      m_eobjs.emplace( alias, pObject );
    }
    for( const auto& alias : m_definition.lockoutObjects[ "entrances" ] )
      m_entranceEObjs.emplace( alias, m_eobjs.at( alias ) );
    for( const auto& alias : m_definition.lockoutObjects[ "exits" ] )
      m_exitEObjs.emplace( alias, m_eobjs.at( alias ) );

    for( const auto& actor : m_definition.participants )
    {
      if( !actor.timelineOnly && !spawnParticipant( actor.layoutId ) )
      {
        removeBNpcs( true );
        m_status = EncounterStatus::UNINITIALIZED;
        throw std::runtime_error( m_definition.key + " missing layout " + std::to_string( actor.layoutId ) );
      }
    }

    if( m_definition.version == 31 )
    {
      // A single lethal hit must not skip a mandatory add phase between updates.
      for( const auto& wave : m_definition.waves )
        if( wave.holdSource )
          getBNpc( wave.source )->setInvincibilityType( Common::InvincibilityStayAlive );
      updateWaves( 0 );
      setEntranceEObjLocked( false );
      setExitEObjLocked( true );
      runLifecycle( "onReset" );
      return;
    }

    for( const auto& eobj : m_definition.onInitEObjList )
    {
      auto pEObj = m_pTeri->getEObjByName( eobj.name );

      if( !pEObj )
      {
        pEObj = m_pTeri->addEObj( eobj.name, eobj.baseId, eobj.boundInstanceId, eobj.instanceId, eobj.state,
                                  eobj.pos, eobj.scale, eobj.rotation, eobj.permissionInvisibility );
      }

      if( pEObj )
      {
        pEObj->setPos( eobj.pos );
        pEObj->setRot( eobj.rotation );
        pEObj->setScale( eobj.scale );
        pEObj->setState( eobj.state );
        pEObj->setPermissionInvisibility( eobj.permissionInvisibility );
        pEObj->setCollisionEnabled( eobj.collisionDefaultEnabled );
        pEObj->setAnimation( eobj.animation );

        m_eobjs.emplace( pEObj->getName(), pEObj );
        m_setupEObjs.emplace( pEObj->getName(), eobj );
      }
    }

    // setup entrance eobjs
    for( const auto& entrance : m_definition.entrances )
    {
      auto pEObj = m_pTeri->getEObjByName( entrance.name );

      if( !pEObj )
      {
        pEObj = m_pTeri->addEObj( entrance.name, entrance.baseId, entrance.boundInstanceId, entrance.instanceId, entrance.state,
                                  entrance.pos, entrance.scale, entrance.rotation, entrance.permissionInvisibility );
      }

      if( pEObj )
      {
        pEObj->setPos( entrance.pos );
        pEObj->setRot( entrance.rotation );
        pEObj->setScale( entrance.scale );
        pEObj->setState( entrance.state );
        pEObj->setPermissionInvisibility( entrance.permissionInvisibility );
        pEObj->setCollisionEnabled( entrance.collisionDefaultEnabled );
        pEObj->setAnimation( entrance.animation );

        m_setupEObjs.emplace( pEObj->getName(), entrance );
        m_entranceEObjs.emplace( pEObj->getName(), pEObj );
        m_eobjs.emplace( pEObj->getName(), pEObj );
      }
    }

    // setup exit eobjs
    for( const auto& exit : m_definition.exits )
    {
      auto pEObj = m_pTeri->getEObjByName( exit.name );

      if( !pEObj )
      {
        pEObj = m_pTeri->addEObj( exit.name, exit.baseId, exit.boundInstanceId, exit.instanceId, exit.state,
                                  exit.pos, exit.scale, exit.rotation, exit.permissionInvisibility );
      }

      if( pEObj )
      {
        pEObj->setPos( exit.pos );
        pEObj->setRot( exit.rotation );
        pEObj->setScale( exit.scale );
        pEObj->setState( exit.state );
        pEObj->setPermissionInvisibility( exit.permissionInvisibility );
        pEObj->setCollisionEnabled( exit.collisionDefaultEnabled );
        pEObj->setAnimation( exit.animation );

        m_setupEObjs.emplace( pEObj->getName(), exit );
        m_exitEObjs.emplace( pEObj->getName(), pEObj );
        m_eobjs.emplace( pEObj->getName(), pEObj );
      }
    }
  }

  void Encounter::runLifecycle( const std::string& event )
  {
    if( !m_definition.lifecycle.contains( event ) )
      return;

    for( const auto& step : m_definition.lifecycle.at( event ) )
    {
      const auto& args = step.at( "data" );
      auto pObject = m_eobjs.at( args.at( "target" ).get< std::string >() );
      if( step.at( "type" ) == "setEObjTimeline" )
        TimepointDataEObjTimeline( args ).apply( *pObject );
      else
      {
        pObject->setState( args.at( "state" ).get< uint8_t >() );
        if( args.contains( "permissionInvisibility" ) )
          pObject->setPermissionInvisibility( args.at( "permissionInvisibility" ).get< uint8_t >() );
        if( args.contains( "surface" ) )
          pObject->setCollisionSurface( Common::Navi::parseSurface( args.at( "surface" ).get< std::string >() ) );
        if( args.contains( "collision" ) )
          pObject->setCollisionEnabled( args.at( "collision" ).get< bool >() );
      }
    }
  }

  Entity::BNpcPtr Encounter::spawnParticipant( uint32_t layoutId, uint32_t flags, uint32_t mask, uint32_t invincibility,
                                               const Common::Vector3* pPos, float rot, std::optional< Entity::CharaPtr > initialTarget )
  {
    if( auto pExisting = getBNpc( layoutId ) )
    {
      if( pExisting->isAlive() )
      {
        if( initialTarget )
          engageAdd( *pExisting, *initialTarget );
        return pExisting;
      }
      removeBNpc( layoutId );
      m_pTeri->removeActor( pExisting );
    }

    auto it = std::find_if( m_definition.participants.begin(), m_definition.participants.end(),
                            [ layoutId ]( const auto& entry ) { return entry.layoutId == layoutId; } );
    const bool defined = it != m_definition.participants.end();
    if( !defined && m_definition.version == 31 )
      return nullptr;

    const auto hp = defined ? it->hp : 100u;
    const auto type = defined ? it->type : Common::BNpcType::Enemy;
    auto pBNpc = m_pTeri->getActiveBNpcByLayoutId( layoutId );
    if( pBNpc && m_definition.version == 31 )
    {
      Logger::error( "Encounter {} cannot take ownership of active layout {}", m_definition.key, layoutId );
      return nullptr;
    }
    const bool create = !pBNpc;
    // A FATE actor can start partway along a route. Initialize the local
    // copy at that point so its home position and level match the arena.
    const auto position = m_definition.spawnPositions.find( layoutId );
    if( create && defined && m_definition.fate.id && it->level && position != m_definition.spawnPositions.end() )
      pBNpc = m_pTeri->createEncounterBNpc( *it, layoutId, m_definition.fate.level, pPos ? *pPos : position->second );
    else if( create && defined && it->baseId && !m_definition.fate.id )
    {
      if( !pPos || m_nextWave >= m_definition.waves.size() )
        return nullptr;
      auto pSource = getBNpc( m_definition.waves[ m_nextWave ].source );
      if( !pSource )
        return nullptr;
      pBNpc = m_pTeri->createEncounterBNpc( *it, layoutId, pSource->getLevel(), *pPos );
    }
    else if( create )
      pBNpc = m_pTeri->createBNpcFromLayoutIdNoPush( layoutId, hp, type );
    if( !pBNpc )
      return nullptr;

    auto baseFlags = defined ? it->flags : pBNpc->getFlags();
    pBNpc->resetFlags( ( baseFlags & ~mask ) | ( flags & mask ) );
    if( !invincibility && pBNpc->hasFlag( Entity::Invincible ) )
      invincibility = Common::InvincibilityIgnoreDamage;
    if( !invincibility && pBNpc->hasFlag( Entity::StayAlive ) )
      invincibility = Common::InvincibilityStayAlive;
    pBNpc->setInvincibilityType( static_cast< Common::InvincibilityType >( invincibility ) );
    if( hp )
      pBNpc->setEncounterHp( hp );
    // Healing objectives must already be wounded in the first spawn packet.
    if( create && defined && it->initialHp )
      pBNpc->setHp( it->initialHp );
    if( !pPos && position != m_definition.spawnPositions.end() )
      pPos = &position->second;
    if( pPos )
    {
      pBNpc->setPos( *pPos, !create );
      pBNpc->setRot( rot );
    }

    auto names = m_pTimeline->getSubActorNames( layoutId );
    if( !create && !names.empty() )
      return nullptr;
    pBNpc->setFateId( m_definition.fate.id );
    if( m_definition.instanceOwned && m_pDirector )
      pBNpc->setDirectorId( m_pDirector->getDirectorId() );
    // Publish the guard's link before the third Needles cast.
    if( m_pTeri->getTerritoryTypeId() == 367 && layoutId == 70002614 )
      if( auto source = getBNpc( 4893336 ) )
        pBNpc->setChannelingTarget( source->getId() );
    // Publish the native Adjudicator attachment with the initial spawn.
    if( m_pTeri->getTerritoryTypeId() == 367 && layoutId >= 70002601 && layoutId <= 70002603 )
      if( auto parent = getBNpc( 4893332 ) )
        pBNpc->attachPart( *parent );
    // Populate the spawn packet before pushActor exposes the add to players.
    if( defined && it->timelineOnly && m_nextWave < m_definition.waves.size() )
    {
      const auto& wave = m_definition.waves[ m_nextWave ];
      pBNpc->setDisplayFlags( m_definition.waveSpawnFlags );
      const auto& parts = wave.protectors.empty() ? wave.layouts : wave.protectors;
      if( wave.exposePart && std::find( parts.begin(), parts.end(), layoutId ) != parts.end() )
      {
        auto source = getBNpc( wave.source );
        if( !source || !pBNpc->attachPart( *source ) )
        {
          Logger::error( "Encounter {} cannot attach part {} to {}", m_definition.key, layoutId, wave.source );
          return nullptr;
        }
      }
      if( wave.tetherProtectors && std::find( wave.protectors.begin(), wave.protectors.end(), layoutId ) != wave.protectors.end() )
        if( auto source = getBNpc( wave.source ) )
          pBNpc->setChannelingTarget( source->getId() );
    }
    const auto& fate = m_definition.fate;
    if( fate.id && type == Common::BNpcType::Friendly )
    {
      pBNpc->setDirectorId( Common::FATE_DIRECTOR_ID );
      constexpr uint32_t stationary = Entity::Immobile | Entity::Invincible | Entity::AutoAttackDisabled;
      const bool offersDialogue = fate.introDialogue && ( pBNpc->getFlags() & stationary ) == stationary;
      if( layoutId == fate.startLayout && ( fate.collection || offersDialogue ) )
      {
        // Enable dialogue without changing the model or turning combat allies into event NPCs.
        constexpr uint32_t eventNpcSystem = 0x04;
        pBNpc->setDisplayFlags( pBNpc->getDisplayFlags() | eventNpcSystem );
      }
    }
    pBNpc->createSubActors( names );
    // Concurrent plumes, ice circles and meteors need independent cast IDs
    // so one player's warning cannot replace another's.
    if( layoutId == 4126284 || layoutId == 4270034 || layoutId == 5778003 || layoutId == 4039257 ||
        layoutId == 4505862 || layoutId == 4598120 || layoutId == 4598126 || layoutId == 4600223 || layoutId == 4620364 ||
        layoutId == 4685199 || layoutId == 4724952 || layoutId == 4297322 || layoutId == 4297360 )
      for( const auto& name : names )
        pBNpc->getSubActor( name )->actorId = m_pTeri->getNextActorId();
    addBNpc( pBNpc, isLocked() );
    if( !m_definition.ambient )
      applyCombatProfile( *pBNpc );
    // In the first arena Ultima only takes chip damage during the two
    // opening ray volleys. Protect the pulling hit as well as later ones.
    // Cuca Fera's shell resists normal hits. Bertha deals fixed damage.
    if( ( layoutId == 4305689 && m_pTeri->getTerritoryTypeId() == 224 ) ||
        ( layoutId == 9250002 && m_pTeri->getTerritoryTypeId() == 365 ) )
    {
      auto ward = StatusEffect::make_StatusEffect( 350, pBNpc, pBNpc, 0, 3000 );
      ward->setFlag( static_cast< uint32_t >( Common::StatusEffectFlag::BuffCategory ) |
                     static_cast< uint32_t >( Common::StatusEffectFlag::RemoveOnDeath ) );
      ward->setModifier( Common::ParamModifier::DamageTakenPercent, -99 );
      pBNpc->addStatusEffect( ward );
    }
    if( defined && it->completionRole == EncounterBNpcCompletionRole::Required )
      m_bossBnpcs.emplace( pBNpc->getId(), pBNpc );
    // An engaged wave with no surviving target chooses a new one. An ordinary
    // participant has no engagement request and stays idle.
    if( initialTarget && !pBNpc->hasFlag( Entity::PassiveObject ) )
      engageAdd( *pBNpc, *initialTarget, create );
    else if( create )
      m_pTeri->pushActor( pBNpc );
    return pBNpc;
  }

  void Encounter::setDefinition( const EncounterDefinition& definition )
  {
    m_definition = definition;
  }

  FateDefeat Encounter::onParticipantDefeated( Entity::BNpc& npc )
  {
    // Match the actual spawn, since distinct templates can share a client layout.
    uint32_t layout = 0;
    if( getBNpc( npc.getLayoutId() ).get() == &npc )
      layout = npc.getLayoutId();
    else
    {
      for( const auto& [ key, slots ] : m_spawnSlots )
      {
        if( std::find( slots.begin(), slots.end(), npc.getId() ) != slots.end() )
        {
          layout = key.second;
          break;
        }
      }
    }

    if( !layout )
      return {};
    if( auto pSpawner = m_pTimeline->getDefeatSpawner( layout ) )
      spawnWave( npc.getAsBNpc(), *pSpawner );
    for( const auto& actor : m_definition.participants )
      if( actor.layoutId == layout )
        return actor.onDefeat;
    return {};
  }

  bool Encounter::hasLivingSpawn( uint32_t layoutId ) const
  {
    for( const auto& [ key, slots ] : m_spawnSlots )
    {
      if( key.second != layoutId )
        continue;
      for( auto id : slots )
      {
        auto pChild = m_pTeri->getActiveBNpcByEntityId( id );
        if( pChild && pChild->isAlive() && pChild->getTriggerOwnerId() == key.first )
          return true;
      }
    }
    return false;
  }

  void Encounter::engageAdd( Entity::BNpc& add, Entity::CharaPtr target, bool publish )
  {
    if( !publish && ( !add.isAlive() || add.hateListGetHighest() ) )
      return;

    if( target && ( !target->isAlive() || target->getTerritoryId() != m_pTeri->getGuId() ) )
      target.reset();
    // Before lockout the range scan may not have registered the whole party yet.
    auto players = m_playersInside;
    if( !isLocked() )
      for( const auto& [ id, player ] : m_pTeri->getPlayers() )
        if( isPositionInside( player->getPos() ) )
          players.insert( player );

    // Replacement waves can arrive after the previous enemy cleared its hate list.
    // Virtual party members have no territory cell and are absent from getPlayers().
    if( !target )
    {
      std::set< Entity::GameObjectPtr > candidates;
      for( const auto& player : players )
      {
        candidates.insert( player );
        OfflineParty::addActionTargets( *player, candidates, false, false );
      }
      float nearest = std::numeric_limits< float >::max();
      for( const auto& actor : candidates )
      {
        auto player = actor->getAsPlayer();
        if( !player || !player->isAlive() || player->getTerritoryId() != add.getTerritoryId() ||
            player->getBoundEncounterId() != add.getBoundEncounterId() ||
            !isPositionInside( player->getPos() ) )
          continue;
        const auto distance = Common::Util::distance( player->getPos(), add.getPos() );
        if( distance < nearest || ( distance == nearest && target && player->getId() < target->getId() ) )
        {
          nearest = distance;
          target = player;
        }
      }
    }
    // Galvanth's adds carry MainTarget in Create. Publish the NPC before
    // sending hate letters or battle controls referencing its entity ID.
    if( publish )
    {
      if( target && add.getTerritoryTypeId() == 160 && add.getBNpcBaseId() == 2293 )
        add.setChannelingTarget( target->getId() );
      if( target )
        add.setTargetId( target->getId() );
      m_pTeri->pushActor( add.getAsBNpc() );
    }
    if( !target )
      return;

    // Inherit only the target. Give a companion the smallest distinct lead over
    // its owner, who needs a hate entry for the enemy list, combat and kill credit.
    if( target->isPlayer() && OfflineParty::isCompanion( target->getId() ) )
    {
      for( const auto& owner : players )
      {
        if( !owner->isAlive() || owner->getTerritoryId() != add.getTerritoryId() || OfflineParty::isCompanion( owner->getId() ) ||
            !owner->getPartyId() || owner->getPartyId() != target->getAsPlayer()->getPartyId() ||
            owner->getBoundEncounterId() != add.getBoundEncounterId() )
          continue;
        add.hateListAdd( target, 2 );
        add.hateListUpdate( owner, 1 );
        break;
      }
    }
    add.aggro( target );
  }

  void Encounter::engageFateDefenders( const Entity::BNpcPtr& enemy ) const
  {
    bool engaged = false;
    for( const auto& defender : m_definition.participants )
    {
      if( defender.type != Common::BNpcType::Friendly ||
          ( !defender.combatAlly && defender.onDefeat.type != FateDefeat::Type::Fail ) )
      {
        continue;
      }

      // The initial defender owns the layout. Reinforcements share it in the director's wave slots.
      const bool objective = !defender.combatAlly && !m_definition.fate.escortPathId;
      const auto engage = [ & ]( const Entity::BNpcPtr& guard )
      {
        if( !guard || !guard->isAlive() )
        {
          return;
        }
        if( objective )
        {
          // A player can pull an attacker off a defense objective with one hit.
          // Keep the other objectives on the list if the first one falls.
          enemy->hateListAdd( guard, 1 );
          if( engaged )
          {
            return;
          }
        }
        enemy->aggro( guard );
        if( defender.combatAlly )
        {
          guard->aggro( enemy );
        }
        engaged = true;
      };
      engage( getBNpc( defender.layoutId ) );
      const auto wave = m_spawnSlots.find( { 0, defender.layoutId } );
      if( defender.combatAlly && wave != m_spawnSlots.end() )
      {
        for( auto id : wave->second )
        {
          auto guard = m_pTeri->getActiveBNpcByEntityId( id );
          if( guard && !guard->getTriggerOwnerId() && guard->getFateId() == m_definition.fate.id )
          {
            engage( guard );
          }
        }
      }
      if( engaged && !objective )
      {
        break;
      }
    }
  }

  void Encounter::spawnWave( Entity::BNpcPtr pOwner, const TimepointDataBNpcSpawner& spawner,
                             std::vector< Entity::BNpcPtr >* created )
  {
    auto it = std::find_if( m_definition.participants.begin(), m_definition.participants.end(), [ & ]( const auto& actor ) {
      return actor.layoutId == spawner.m_layoutId && ( actor.timelineOnly || ( !pOwner && actor.combatAlly ) );
    } );
    if( it == m_definition.participants.end() )
      return;

    if( !m_definition.fate.id && pOwner && !spawner.m_positions.empty() &&
        ( spawner.m_positions.size() < spawner.m_maxCount ||
          std::any_of( spawner.m_positions.begin(), spawner.m_positions.end(),
                       []( const auto& pos ) { return pos.size() < 3; } ) ) )
      return;

    // Repeated layouts cannot use the single participant index. Keep slots per owner and layout.
    const auto ownerId = pOwner ? pOwner->getId() : 0;
    auto& slots = m_spawnSlots[ { ownerId, it->layoutId } ];
    if( slots.size() < spawner.m_maxCount )
      slots.resize( spawner.m_maxCount );
    uint32_t living = 0;
    for( auto& id : slots )
    {
      if( !id )
        continue;
      auto pChild = m_pTeri->getActiveBNpcByEntityId( id );
      if( pChild && pChild->isAlive() && pChild->getTriggerOwnerId() == ownerId )
        ++living;
      else
        id = 0;
    }

    uint32_t spawned = 0;
    for( uint32_t slot = 0; slot < spawner.m_maxCount && living < spawner.m_maxCount && spawned < spawner.m_count; ++slot )
    {
      if( slots[ slot ] )
        continue;
      Entity::BNpcPtr pChild;
      if( m_definition.fate.id )
      {
        Common::Vector3 position{};
        if( pOwner )
        {
          position = pOwner->getPos();
          if( !spawner.m_offsets.empty() )
          {
            const auto& offset = spawner.m_offsets.at( slot );
            position = Common::Util::getOffsettedPosition( position, pOwner->getRot(), offset[ 0 ], offset[ 1 ], offset[ 2 ] );
          }
        }
        else
        {
          const auto& pos = spawner.m_positions.at( slot );
          position = { pos[ 0 ], pos[ 1 ], pos[ 2 ] };
        }
        const auto layout = spawner.m_spawnLayouts.empty() ? 0u : spawner.m_spawnLayouts.at( slot );
        pChild = m_pTeri->createEncounterBNpc( *it, layout, m_definition.fate.level, position );
        if( pChild )
          pChild->setTriggerOwnerId( ownerId );
      }
      else if( pOwner )
        pChild = m_pTeri->createBNpcFromLayoutIdNoPush( it->layoutId, it->hp, it->type, ownerId );
      if( !pChild )
        return;
      if( !m_definition.fate.id )
      {
        if( !spawner.m_positions.empty() )
        {
          const auto& pos = spawner.m_positions[ slot ];
          pChild->setPos( { pos[ 0 ], pos[ 1 ], pos[ 2 ] }, false );
        }
        else if( !spawner.m_offsets.empty() )
        {
          const auto& offset = spawner.m_offsets[ slot ];
          pChild->setPos( Common::Util::getOffsettedPosition( pChild->getSpawnPos(), pOwner->getRot(), offset[ 0 ], offset[ 1 ], offset[ 2 ] ), false );
        }
      }
      if( !spawner.m_emitters.empty() )
      {
        auto pEmitter = pOwner->getSubActor( spawner.m_emitters[ spawned ] );
        if( !pEmitter )
          return;
        pEmitter->pos = pChild->getPos();
      }
      if( it->hp )
        pChild->setEncounterHp( it->hp );
      pChild->setFateId( m_definition.fate.id );
      if( m_definition.fate.id )
        applyCombatProfile( *pChild );
      if( m_definition.instanceOwned && m_pDirector )
        pChild->setDirectorId( m_pDirector->getDirectorId() );
      if( it->combatAlly )
      {
        pChild->setDirectorId( Common::FATE_DIRECTOR_ID );
      }
      pChild->resetFlags( it->flags | Entity::EncounterAdd );
      if( isLocked() )
        bindActor( pChild );
      if( auto pTarget = pOwner ? pOwner->hateListGetHighest() : nullptr; pTarget && pTarget->isAlive() )
        engageAdd( *pChild, pTarget, true );
      else
      {
        m_pTeri->pushActor( pChild );
        if( !pOwner && m_definition.fate.id && it->type == Common::BNpcType::Enemy )
        {
          // Survivor Rats starts on opposite sides of the arena. Split each
          // wave between the remaining Blades, with a second target if one
          // falls. A player can pull an attacker with a single damaging hit.
          if( m_definition.fate.id == 375 )
          {
            std::vector< Entity::BNpcPtr > guards;
            for( const auto& defender : m_definition.participants )
              if( defender.combatAlly )
                if( auto guard = getBNpc( defender.layoutId ); guard && guard->isAlive() )
                  guards.push_back( guard );
            if( !guards.empty() )
            {
              auto target = guards[ slot % guards.size() ];
              for( const auto& guard : guards )
                pChild->hateListAdd( guard, guard == target ? 2 : 1 );
              pChild->aggro( target );
              target->aggro( pChild );
            }
            else if( auto controller = pChild->getController() )
            {
              // NoRoam also blocks scripted paths. Keep advancing even
              // without a guard, but allow a player to intercept the march.
              pChild->removeFlag( Entity::NoRoam );
              controller->pathTo( m_definition.position, 2.f, AI::Controller::Controller::Interruptible, {},
                [ weak = std::weak_ptr< Entity::BNpc >( pChild ) ] {
                  if( auto npc = weak.lock() )
                    npc->setFlag( Entity::NoRoam );
                } );
            }
          }
          else
          {
            engageFateDefenders( pChild );
          }
        }
      }
      if( created )
        created->push_back( pChild );
      slots[ slot ] = pChild->getId();
      if( it->completionRole == EncounterBNpcCompletionRole::Required )
        m_bossBnpcs.emplace( pChild->getId(), pChild );
      ++living;
      ++spawned;
    }
  }

  void Encounter::notifyEvent( const std::string& event, Entity::CharaPtr pInstigator )
  {
    if( !m_pTimeline || event.empty() )
      return;
    for( const auto& actor : m_definition.participants )
    {
      if( actor.spawnEvent == event )
      {
        auto pActor = spawnParticipant( actor.layoutId );
        if( pActor && actor.targetInstigator && pInstigator )
          pActor->aggro( pInstigator );
      }
      if( actor.despawnEvent == event )
      {
        if( auto pActor = getBNpc( actor.layoutId ) )
        {
          removeBNpc( actor.layoutId );
          m_pTeri->removeActor( pActor );
        }
      }
    }
  }

  Entity::BNpcPtr Encounter::deviceSource() const
  {
    // The device is reusable until every living piece has reached the last
    // size. A later blast may hit pieces of several different sizes at once.
    for( const auto& [ id, actor ] : m_bossBnpcs )
      if( actor->isAlive() && actor->hasFlag( Entity::Invincible ) )
        return actor;
    return nullptr;
  }

  void Encounter::splitInBlast( const Common::Vector3& origin, float radius )
  {
    std::vector< Entity::BNpcPtr > hit;
    for( const auto& [ id, actor ] : m_bossBnpcs )
      if( actor->isAlive() && actor->hasFlag( Entity::Invincible ) &&
          Common::Util::distance( origin, actor->getPos() ) <= radius + actor->getRadius() )
        hit.push_back( actor );

    const auto& waves = m_definition.waves;
    for( const auto& parent : hit )
    {
      size_t stage = 0;
      while( stage < waves.size() && parent->getLayoutId() != ( stage ? waves[ stage - 1 ].fragmentLayout : waves.front().source ) )
        ++stage;
      if( stage == waves.size() )
        continue;
      const auto& wave = waves[ stage ];
      auto prototype = std::find_if( m_definition.participants.begin(), m_definition.participants.end(),
        [ & ]( const auto& actor ) { return actor.layoutId == wave.fragmentLayout; } );
      if( prototype == m_definition.participants.end() )
        continue;

      // Build both children before replacing the parent. Spawn on the actual
      // impact site, not at the template's authored start position.
      std::vector< Entity::BNpcPtr > children;
      for( uint32_t i = 0; i < wave.fragmentCount; ++i )
      {
        auto pos = parent->getPos();
        pos.x += ( static_cast< float >( i ) - ( wave.fragmentCount - 1 ) * 0.5f ) * 1.2f;
        auto child = m_pTeri->createEncounterBNpc( *prototype, wave.fragmentLayout, parent->getLevel(), pos );
        if( !child )
          break;
        child->setTriggerOwnerId( parent->getId() );
        child->setDirectorId( parent->getDirectorId() );
        child->resetFlags( prototype->flags );
        child->setEncounterHp( prototype->hp );
        if( stage + 1 < waves.size() )
        {
          child->setFlag( Entity::Invincible );
          child->setInvincibilityType( Common::InvincibilityIgnoreDamage );
        }
        children.push_back( child );
      }
      if( children.size() != wave.fragmentCount )
        continue;
      for( const auto& child : children )
      {
        m_spawnSlots[ { parent->getId(), wave.fragmentLayout } ].push_back( child->getId() );
        m_bossBnpcs.emplace( child->getId(), child );
        if( isLocked() )
          bindActor( child );
        engageAdd( *child, parent->hateListGetHighest(), true );
      }
      parent->hateListClear();
      if( getBNpc( parent->getLayoutId() ) == parent )
        removeBNpc( parent->getLayoutId() );
      else
      {
        m_bossBnpcs.erase( parent->getId() );
        unbindActor( parent );
      }
      m_pTeri->removeActor( parent );
      m_nextWave = std::max( m_nextWave, std::min( stage + 1, waves.size() - 1 ) );
    }
    if( !deviceSource() )
      m_nextWave = waves.size();
    m_completedWaves = m_nextWave;
  }

  Entity::EventObjectPtr Encounter::getAvailableDevice() const
  {
    if( m_status == EncounterStatus::ACTIVE && m_isle.tree )
      return m_isle.tree;
    if( m_status == EncounterStatus::ACTIVE && m_city.omenAt && !m_city.gateUntil )
    {
      // Give a player the first choice. A companion can finish their pair.
      const auto now = Common::Util::getTimeMs();
      if( m_city.opened && now < m_city.omenAt + 6500 )
        return nullptr;
      for( unsigned i = 0; i < 8; ++i )
        if( !( m_city.consumed & ( 1u << i ) ) && ( !m_city.opened || i == ( ( m_city.opened - 1 ) ^ 2u ) ) )
          return m_pTeri->getAsInstanceContent()->getEObjByName( "Diabolicalgate_" + std::to_string( i ) );
    }
    if( m_status == EncounterStatus::ACTIVE && m_halatali.device )
      return m_halatali.device;
    if( m_status == EncounterStatus::ACTIVE && m_nextWave > m_completedWaves )
    {
      const auto& phase = m_definition.waves[ m_nextWave - 1 ];
      if( m_nextSwitch < phase.switches.size() )
      {
        for( auto layout : phase.protectors )
          if( auto add = getBNpc( layout ); add && add->isAlive() )
            return nullptr;
        if( auto instance = m_pTeri->getAsInstanceContent() )
          return instance->getEObjByName( phase.switches[ m_nextSwitch ] );
      }
    }
    if( m_status != EncounterStatus::ACTIVE || m_deviceActive || m_nextWave >= m_definition.waves.size() ||
        m_completedWaves != m_nextWave )
      return nullptr;

    const auto& wave = m_definition.waves[ m_nextWave ];
    if( wave.device.empty() || !deviceSource() )
      return nullptr;

    auto pInstance = m_pTeri->getAsInstanceContent();
    return pInstance ? pInstance->getEObjByName( wave.device ) : m_pTeri->getEObjByName( wave.device );
  }

  bool Encounter::activateDevice( const std::string& name, Entity::Player* player )
  {
    if( m_pTeri->getTerritoryTypeId() == 361 )
      return player && m_status == EncounterStatus::ACTIVE && dropBanana( name, *player );
    if( m_pTeri->getTerritoryTypeId() == 363 )
      return player && m_status == EncounterStatus::ACTIVE && openLostGate( name, *player );
    if( player && m_pTeri->getTerritoryTypeId() == 360 && m_status == EncounterStatus::ACTIVE )
    {
      auto object = m_pTeri->getAsInstanceContent()->getEObjByName( name );
      if( !object || !player->isAlive() || player->hasStatusEffect( 434 ) ||
          player->getTerritoryId() != m_pTeri->getGuId() || Common::Util::distance( player->getPos(), object->getPos() ) > 5.f )
        return false;
      if( m_halatali.cast && m_halatali.cast->getId() == 2099 && object->getBaseId() >= 2003642 && object->getBaseId() <= 2003645 )
      {
        const auto mask = 1u << ( object->getBaseId() - 2003642 );
        if( ( m_halatali.orbs & mask ) || player->hasStatusEffect( 476 ) )
          return false;
        m_halatali.orbs |= mask;
        player->addStatusEffect( StatusEffect::make_StatusEffect( 476, player->getAsChara(), player->getAsChara(), 12000, 3000 ) );
        return true;
      }
      if( m_halatali.device != object )
        return false;
      if( name == "Mammetactivator" )
      {
        auto mammet = getBNpc( 4620352 );
        if( !mammet || !Common::Service< Manager::ActionMgr >::ref().handleTargetedAction( *mammet, 2074, mammet->getId(), 0 ) )
          return false;
        m_halatali.wall = mammet->getCurrentAction();
        m_halatali.device.reset();
      }
      else
        releaseStandstill();
      return true;
    }
    auto pDevice = getAvailableDevice();
    if( !pDevice || pDevice->getName() != name || m_halatali.device )
      return false;
    if( m_nextWave > m_completedWaves )
    {
      ++m_nextSwitch;
      return true;
    }

    const auto& wave = m_definition.waves[ m_nextWave ];
    auto pSource = deviceSource();
    if( !pSource )
      return false;
    Entity::BNpcPtr charge;
    for( auto layout : wave.layouts )
    {
      auto pNpc = spawnParticipant( layout, 0, 0, 0, nullptr, 0.f, charge ? charge : pSource->hateListGetHighest() );
      if( !pNpc )
        return false;
      if( layout == wave.layouts.front() && pNpc->hasFlag( Entity::DeviceCharge ) )
        charge = pNpc;
      else if( charge && !pNpc->hateListHasActor( charge ) )
        pNpc->aggro( charge ); // A surviving quencher can intercept the replacement cap.
    }
    if( charge && wave.layouts.size() > 1 )
      for( const auto& [ id, player ] : m_pTeri->getPlayers() )
        Network::Util::Packet::sendChat( *player, Common::ChatType::SystemMessage, "A spriggan is attacking the blasting cap!" );
    m_detonationTime = 0;
    m_detonationCast.reset();
    m_deviceActive = true;
    return true;
  }

  void Encounter::restrain( const Entity::CharaPtr& target, const Entity::BNpcPtr& prison, uint16_t status )
  {
    if( !target || !prison || !Common::Service< Data::ExdData >::ref().getRow< Excel::Status >( status ) )
      return;
    auto effect = StatusEffect::make_StatusEffect( status, prison, target, 0, 3000 );
    if( status == 421 )
      effect->setFlag( effect->getFlag() | static_cast< uint32_t >( Common::StatusEffectFlag::LockMovement ) |
                       static_cast< uint32_t >( Common::StatusEffectFlag::LockActions ) );
    target->addStatusEffect( effect );
    m_prisonLayout = prison->getLayoutId();
    m_pCaptive = target;
    m_pRestraint = effect;
    if( auto player = target->getAsPlayer(); ( status == 292 || status == 421 ) && player )
    {
      // Fetters and Devoured lock both movement and actions. Cancel work
      // already in flight and correct any movement sent during the spawn.
      player->setQueuedAction( nullptr );
      if( auto cast = player->getCurrentAction() )
      {
        cast->interrupt();
        player->setCurrentAction( nullptr );
      }
      m_addedAffliction = !player->hasCondition( Common::PlayerCondition::StatusAffliction20 );
      if( m_addedAffliction )
        player->setCondition( Common::PlayerCondition::StatusAffliction20 );
      if( !OfflineParty::isCompanion( player->getId() ) )
        player->setPos( prison->getPos(), false, true );
      else if( status == 421 )
        OfflineParty::displace( *player, prison->getPos() );
    }
  }

  void Encounter::releaseCaptive()
  {
    m_prisonLayout = 0;
    auto pTarget = m_pCaptive.lock();
    auto pEffect = m_pRestraint.lock();
    m_pCaptive.reset();
    m_pRestraint.reset();
    if( m_addedAffliction && pTarget && pTarget->isPlayer() )
      pTarget->getAsPlayer()->removeCondition( Common::PlayerCondition::StatusAffliction20 );
    m_addedAffliction = false;
    if( pTarget && pEffect && pTarget->getStatusEffectById( pEffect->getId() ) == pEffect )
      pTarget->removeSingleStatusEffectById( pEffect->getId() );
  }

  // These casts telegraph mechanics handled by the encounter. An explicit
  // empty effect lets them cast without adding damage or a player job script.
  static const Action::ActionEntry encounterSignal{};

  bool Encounter::updateConsumption( const EncounterWave& wave, uint64_t time )
  {
    auto boss = getBNpc( wave.source );
    if( !boss || !boss->isAlive() )
      return false;
    const bool bloodSword = wave.source == 4509150;
    if( bloodSword )
    {
      // The sacrifices survive lethal damage at 1 HP until Blood Sword.
      for( auto layout : wave.layouts )
        if( auto add = getBNpc( layout ); add && add->getHp() == 1 )
          add->setFlag( Entity::AutoAttackDisabled | Entity::Immobile );
    }
    if( boss->getCurrentAction() || time < m_nextConsume )
      return m_consumingLayout || m_consumedName;

    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    if( !m_consumingLayout && !m_consumedName )
    {
      for( auto layout : wave.layouts )
      {
        auto add = getBNpc( layout );
        if( !add || !add->isAlive() )
          continue;
        if( !actions.handleTargetedAction( *boss, wave.consumeAction, add->getId(), 0, 0,
                                           bloodSword ? &encounterSignal : nullptr ) )
          return false;
        m_consumingLayout = layout;
        m_consumeCast = boss->getCurrentAction();
        if( bloodSword )
        {
          m_nextConsume = time + 4000;
          return true;
        }
        if( m_consumeCast )
          return true;
        break;
      }
    }

    if( m_consumingLayout )
    {
      auto add = getBNpc( m_consumingLayout );
      m_consumingLayout = 0;
      const bool interrupted = m_consumeCast && m_consumeCast->isInterrupted();
      m_consumeCast.reset();
      if( interrupted || !add || !add->isAlive() )
      {
        if( bloodSword )
          m_consumedName = 0;
        return false;
      }

      if( bloodSword )
      {
        if( !m_consumedName )
        {
          // Fatal Allure +4s: freeze the remaining HP for both the heal and rain.
          if( !actions.handleTargetedAction( *boss, 1610, add->getId(), 0, 0, &encounterSignal ) )
          {
            m_consumingLayout = add->getLayoutId();
            return true;
          }
          boss->heal( add->getHp() );
          add->setInvincibilityType( Common::InvincibilityIgnoreDamage );
          add->setFlag( Entity::Untargetable | Entity::Immobile | Entity::AutoAttackDisabled );
          m_consumedName = add->getBNpcNameId();
          m_consumingLayout = add->getLayoutId();
          m_nextConsume = time + 2000;
          return true;
        }

        // The logs separate nearly depleted, partially weakened and healthy
        // sacrifices. The exact boundaries between the three tiers are estimates.
        const auto pct = add->getHpPercent();
        const auto rain = pct < 20 ? 1720u : pct < 60 ? 1721u : 1722u;
        auto target = boss->hateListGetHighest();
        if( !target || !actions.handleTargetedAction( *boss, rain, target->getId(), 0,
                                                       rain == 1720 ? 145 : rain == 1721 ? 440 : 760 ) )
        {
          m_consumingLayout = add->getLayoutId();
          return true;
        }
        m_consumedName = 0;
        // The two Maidservants are consumed about 12.7s apart.
        m_nextConsume = time + 6700;
        add->hateListClear();
        removeBNpc( add->getLayoutId() );
        m_pTeri->removeActor( add );
        return true;
      }

      // Consumed slimes leave the fight without triggering a player kill or EXP.
      m_consumedName = add->getBNpcNameId();
      add->hateListClear();
      removeBNpc( add->getLayoutId() );
      m_pTeri->removeActor( add );
      m_nextConsume = time;
    }
    if( !m_consumedName )
      return false;

    auto rules = m_definition.actions.find( boss->getBNpcNameId() );
    if( rules != m_definition.actions.end() )
      for( const auto& rule : rules->second )
        if( rule.afterConsume == m_consumedName )
        {
          if( time < m_nextConsume + *rule.initialDelayMs )
            return true;
          auto player = randomParticipant( *boss, [ & ]( const auto& candidate ) {
            return Common::Util::distance( boss->getPos(), candidate->getPos() ) <= rule.range;
          } );
          if( player && !actions.handleTargetedAction( *boss, rule.rotation.front(), player->getId(), 0, rule.fallbackPotency ) )
            return true;
          m_nextConsume = time + rule.cooldownMs;
          break;
        }
    m_consumedName = 0;
    return false;
  }

  void Encounter::odinMarker( uint32_t targetId, uint32_t icon )
  {
    if( m_pTeri->getTerritoryTypeId() != 394 )
      return;
    for( const auto& [ key, pPlayer ] : m_pTeri->getPlayers() )
      Network::Util::Packet::sendActorControl( *pPlayer, targetId,
                                               icon ? Network::ActorControl::CombatIndicationShow : 0x24, icon );
  }

  void Encounter::clearOdinMarkers()
  {
    for( auto targetId : m_odinMarkerIds )
      odinMarker( targetId, 0 );
    m_odinMarkerIds.clear();
    m_odinTargets.clear();
    m_odinWarnAt = 0;
  }

  void Encounter::updateWaves( uint64_t time )
  {
    if( m_definition.waves.empty() || m_status == EncounterStatus::FAIL )
      return;

    const bool odin = m_pTeri->getTerritoryTypeId() == 394 && m_definition.waves.front().source == 72002701;
    if( odin )
    {
      auto boss = getBNpc( 72002701 );
      if( !boss || !boss->isAlive() || boss->getHpPercent() <= 15 )
      {
        // Cancel pending landings and leave the final cast free to start.
        clearOdinMarkers();
        m_nextWave = m_completedWaves = m_definition.waves.size();
      }
      else if( m_status == EncounterStatus::ACTIVE && m_nextWave == m_definition.waves.size() &&
               m_completedWaves == m_nextWave && time >= m_odinNextAt )
        m_nextWave = m_completedWaves = 0;
    }

    for( auto it = m_staggerUntil.begin(); it != m_staggerUntil.end(); )
    {
      if( time < it->second )
      {
        ++it;
        continue;
      }
      if( auto boss = getBNpc( it->first ) )
      {
        for( const auto& actor : m_definition.participants )
          if( actor.layoutId == it->first )
            boss->removeFlag( ( Entity::AutoAttackDisabled | Entity::Immobile ) & ~actor.flags );
        boss->removeSingleStatusEffectById( 2 );
        // A regenerating shield is a single repeating wave. Leave the body
        // killable throughout the stagger, even on the first break.
        if( m_definition.waves.front().regeneratePart && boss->isAlive() )
        {
          m_nextWave = m_completedWaves = 0;
          // The restored Soulstone starts a fresh rotation after each stagger.
          m_partRegenerated = true;
          m_actionStates.clear();
        }
      }
      it = m_staggerUntil.erase( it );
    }

    auto holdAfter = [ this ]( const Entity::BNpc& boss, size_t index ) {
      const auto& waves = m_definition.waves;
      return boss.hasFlag( Entity::StayAlive ) || std::any_of( waves.begin() + index, waves.end(), [ & ]( const auto& next ) {
        return next.source == boss.getLayoutId() && next.holdSource;
      } );
    };

    auto blocksWave = [ this, odin ]( uint32_t layout ) {
      auto pNpc = getBNpc( layout );
      // Spears block another throw, but surviving spears cannot block a clear.
      return pNpc && pNpc->isAlive() && ( odin || m_bossBnpcs.count( pNpc->getId() ) );
    };
    auto spawn = [ this ]( const std::vector< uint32_t >& layouts, std::optional< Entity::CharaPtr > pTarget,
                           const Common::Vector3* pPosition = nullptr,
                           const std::vector< Common::Vector3 >* pLandings = nullptr ) {
      for( size_t i = 0; i < layouts.size(); ++i )
      {
        // Per layout landings win; unassigned layouts keep the shared position.
        const auto pPos = pLandings && i < pLandings->size() ? &( *pLandings )[ i ] : pPosition;
        auto target = pTarget;
        if( m_pTeri->getTerritoryTypeId() == 217 && m_definition.key == "MagitekArmor" )
        {
          // The cohort splits between the two missile crews. They can still
          // be pulled off the equipment by players generating enmity.
          const uint32_t crew[] = { 4302729, 4302687, 4302686, 4302731, 4302689, 4302690 };
          for( size_t j = 0; j < 3; ++j )
          {
            auto device = getBNpc( crew[ ( i % 2 ) * 3 + ( i / 2 + j ) % 3 ] );
            if( device && device->isAlive() && !device->hasFlag( Entity::Untargetable ) )
            {
              target = device;
              break;
            }
          }
        }
        auto pNpc = spawnParticipant( layouts[ i ], 0, 0, 0, pPos, 0.f, target );
        if( !pNpc )
        {
          Logger::error( "Encounter {} failed to spawn wave layout {}", m_definition.key, layouts[ i ] );
          setStatus( EncounterStatus::FAIL );
          return false;
        }
      }
      return true;
    };

    // Supporting parts can outlive their wave. Follow the actual parent
    // until the part breaks, even after the encounter advances.
    for( const auto& [ layout, part ] : m_bnpcs )
    {
      if( part->getPartParentId() == Common::INVALID_GAME_OBJECT_ID )
        continue;
      auto parent = m_bossBnpcs.find( part->getPartParentId() );
      if( parent == m_bossBnpcs.end() )
        continue;
      if( part->isAlive() )
        part->updatePartPosition( *parent->second );
      else
        parent->second->setPartState( *part, Entity::BNpc::PartState::Broken );
    }

    if( m_nextWave > m_completedWaves && !m_deviceActive )
    {
      const auto& previous = m_definition.waves[ m_nextWave - 1 ];
      if( previous.consumeAction && updateConsumption( previous, time ) )
        return;
      // Only the tethering adds shield the source. Other adds can outlive that phase.
      const auto& blocking = previous.protectors.empty() ? previous.layouts : previous.protectors;
      if( std::any_of( blocking.begin(), blocking.end(), blocksWave ) || m_nextSwitch < previous.switches.size() )
      {
        if( m_waveDeadline && time >= m_waveDeadline )
        {
          // Damage can change the hate list. Iterate a snapshot of the party.
          auto pSource = getBNpc( previous.source );
          if( pSource )
            for( const auto& pTarget : pSource->getHateList() )
              if( pTarget && pTarget->isPlayer() && pTarget->isAlive() && pTarget->getTerritoryId() == m_pTeri->getGuId() )
                pTarget->die();
          setStatus( EncounterStatus::FAIL );
        }
        return;
      }
      if( previous.source == 70002926 && !previous.protectors.empty() )
        if( auto instance = m_pTeri->getAsInstanceContent(); instance && instance->getDungeon().wildCardRadius() > 0.f )
          return;
      if( previous.source == 70001303 && !previous.protectors.empty() )
        m_actionStates.clear();
      m_completedWaves = m_nextWave;
      m_nextSwitch = 0;
      m_waveDeadline = 0;
      if( previous.captiveStatus )
        releaseCaptive();
      if( !previous.protectors.empty() || previous.source == 4509150 )
        if( auto pBoss = getBNpc( previous.source ) )
        {
          pBoss->setInvincibilityType( holdAfter( *pBoss, m_nextWave ) ? Common::InvincibilityStayAlive : Common::InvincibilityNone );
          if( previous.takeoffAction && pBoss->isAlive() )
          {
            jump( *pBoss, time, previous.staggerMs, previous.takeoffAction, previous.landingAction );
            // Keep the body hidden until it lands, including flags inherited from the part phase.
            m_jump.flags |= m_partFlags;
          }
          else if( m_partFlags )
            pBoss->removeFlag( m_partFlags );
          m_partFlags = 0;
          if( previous.staggerMs && !previous.takeoffAction && pBoss->isAlive() )
          {
            if( auto cast = pBoss->getCurrentAction() )
              cast->interrupt();
            pBoss->setFlag( Entity::AutoAttackDisabled | Entity::Immobile );
            pBoss->addStatusEffect( StatusEffect::make_StatusEffect( 2, pBoss, pBoss, previous.staggerMs, 3000 ) );
            m_staggerUntil[ previous.source ] = time + previous.staggerMs;
          }
        }
    }
    // Titan Hard has another gaol wave after the heart. Do not let its
    // HP gate replace IgnoreDamage or spawn a gaol during the jump.
    if( m_jump.actor || m_nextWave == m_definition.waves.size() )
      return;

    const auto& wave = m_definition.waves[ m_nextWave ];
    auto pSource = wave.device.empty() ? getBNpc( wave.source ) : deviceSource();
    if( !wave.source )
    {
      for( const auto& [ id, pNpc ] : m_bossBnpcs )
        if( pNpc->isAlive() )
          return;
      if( spawn( wave.layouts, nullptr ) )
        ++m_nextWave;
      return;
    }
    if( !pSource || !pSource->isAlive() )
    {
      // A lethal hit can cross an entire threshold between two updates.
      // Never strand a defeated source waiting to summon an unspawned add.
      while( m_nextWave < m_definition.waves.size() && m_definition.waves[ m_nextWave ].source == wave.source )
        ++m_nextWave;
      return;
    }

    if( odin )
    {
      if( m_odinWarnAt )
      {
        for( size_t i = m_odinTargets.size(); i > 0; --i )
        {
          auto pVictim = m_odinTargets[ i - 1 ].lock();
          if( pVictim && pVictim->isAlive() && pVictim->getTerritoryId() == pSource->getTerritoryId() &&
              isPositionInside( pVictim->getPos() ) )
            continue;
          odinMarker( m_odinMarkerIds[ i - 1 ], 0 );
          m_odinTargets.erase( m_odinTargets.begin() + i - 1 );
          m_odinMarkerIds.erase( m_odinMarkerIds.begin() + i - 1 );
        }
        if( time < m_odinWarnAt + 3000 )
          return;
      }
      else
      {
        if( m_status != EncounterStatus::ACTIVE || pSource->getHpPercent() > wave.hpMax )
          return;
        std::vector< uint32_t > chosen;
        clearOdinMarkers();
        for( size_t i = 0; i < wave.layouts.size() && i < 3; ++i )
        {
          auto pVictim = randomParticipant( *pSource, [ & ]( const auto& pCandidate ) {
            return isPositionInside( pCandidate->getPos() ) &&
                   std::find( chosen.begin(), chosen.end(), pCandidate->getId() ) == chosen.end();
          } );
          if( !pVictim )
            break;
          chosen.push_back( pVictim->getId() );
          m_odinTargets.emplace_back( pVictim );
          m_odinMarkerIds.push_back( pVictim->getId() );
          // Lockon 38 (gun_rain0f) follows the target until Gungnir lands.
          odinMarker( pVictim->getId(), 38 );
          if( auto pPlayer = pVictim->getAsPlayer() )
            Manager::PlayerMgr::sendServerNotice( *pPlayer, "Gungnir will strike your position in 3 seconds." );
        }
        m_odinWarnAt = time;
        m_odinNextAt = time + 45000;
        return;
      }
    }

    // Isgebind visits one window at a time. A fast burn can cross several
    // thresholds, but a surviving visitor must never shield Koshchei or gate a kill.
    if( wave.source == 4240164 && m_nextWave > 0 )
      for( auto layout : m_definition.waves[ m_nextWave - 1 ].layouts )
        if( auto visitor = getBNpc( layout ); visitor && visitor->isAlive() )
          return;

    if( !wave.device.empty() )
    {
      if( !m_deviceActive )
        return;
      auto pCharge = getBNpc( wave.layouts.front() );
      auto releaseAttackers = [ & ] {
        if( !pCharge || !pCharge->hasFlag( Entity::DeviceCharge ) )
          return;
        for( auto layout : wave.layouts )
        {
          auto add = getBNpc( layout );
          if( !add || !add->isAlive() || add == pCharge )
            continue;
          add->hateListRemove( pCharge );
          engageAdd( *add, pSource->hateListGetHighest() );
        }
      };
      if( !pCharge || !pCharge->isAlive() )
      {
        releaseAttackers();
        m_detonationCast.reset();
        m_deviceActive = false;
        return;
      }
      if( !m_detonationTime )
        m_detonationTime = time + wave.fuseMs;
      if( time < m_detonationTime )
        return;

      // The fuse is the chase period. Resolve the split at the end of the
      // actual Self-destruct cast so the floor warning and damage agree.
      if( wave.detonationAction )
      {
        if( pCharge->getCurrentAction() )
          return;
        if( !m_detonationCast )
        {
          if( pCharge->hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) )
            return;
          auto& actions = Common::Service< Manager::ActionMgr >::ref();
          if( !actions.handleTargetedAction( *pCharge, wave.detonationAction, pCharge->getId(), 0, wave.detonationPotency ) )
            return;
          m_detonationCast = pCharge->getCurrentAction();
          if( m_detonationCast )
            return;
        }
        else
        {
          const bool interrupted = m_detonationCast->isInterrupted();
          m_detonationCast.reset();
          if( interrupted )
          {
            m_detonationTime = time + wave.fuseMs;
            return;
          }
        }
      }

      // A missed detonation or a destroyed charge leaves the device available for another attempt.
      m_deviceActive = false;
      const auto origin = pCharge->getPos();
      releaseAttackers();
      pCharge->hateListClear();
      removeBNpc( pCharge->getLayoutId() );
      m_pTeri->removeActor( pCharge );
      splitInBlast( origin, wave.radius );
      return;
    }
    // The Eye's immunity is controlled by its position in the active light.
    const bool crystalVeil = wave.source == 70001301;
    if( !crystalVeil )
      pSource->setInvincibilityType( Common::InvincibilityStayAlive );
    // Praetorium helpers must inherit a live pull target, even at full boss HP.
    const bool openingHelpers = ( m_pTeri->getTerritoryTypeId() == 224 || wave.source == 3995506 ) && wave.hpMax == 100;
    if( pSource->getHpPercent() > wave.hpMax || ( ( wave.holdSource || openingHelpers ) && !pSource->hateListGetHighest() ) )
      return;
    auto pTarget = pSource->hateListGetHighest();
    auto position = pSource->getPos();
    Entity::CharaPtr pCaptive;
    if( wave.captiveStatus )
    {
      pCaptive = randomParticipant( *pSource, [ & ]( const auto& pCandidate ) {
        return pCandidate != pTarget && !pCandidate->hasStatusEffect( wave.captiveStatus );
      } );
      if( pCaptive )
        position = pCaptive->getPos();
    }
    // The Guardian already has its Soulstone before the pull. Publishing
    // it must not start combat with a nearby party.
    std::optional< Entity::CharaPtr > engageTarget = pTarget;
    if( wave.regeneratePart && !pTarget )
      engageTarget.reset();
    // Odin's warned targets keep their current landing at impact. Missing
    // targets fall back to the layout positions for any unfilled spears.
    std::vector< Common::Vector3 > landings;
    if( odin )
    {
      for( const auto& pWeak : m_odinTargets )
        if( auto pVictim = pWeak.lock(); pVictim && pVictim->isAlive() &&
            pVictim->getTerritoryId() == pSource->getTerritoryId() && isPositionInside( pVictim->getPos() ) )
          landings.push_back( pVictim->getPos() );
      clearOdinMarkers();
    }
    if( spawn( wave.layouts, engageTarget, wave.spawnAtSource || pCaptive ? &position : nullptr,
               landings.empty() ? nullptr : &landings ) )
    {
      if( odin )
      {
        // Arm one Gungnir action per completed warning, including repeat throws.
        auto rules = m_definition.actions.find( pSource->getBNpcNameId() );
        if( rules != m_definition.actions.end() )
          for( size_t i = 0; i < rules->second.size(); ++i )
            if( rules->second[ i ].rotation.front() == 3151 )
              m_actionStates.erase( ( static_cast< uint64_t >( pSource->getId() ) << 32 ) | i );
        m_nextActionUpdate = 0;
      }
      if( wave.source == 4272307 && !m_pTeri->getPlayers().empty() )
        if( auto instance = m_pTeri->getAsInstanceContent() )
          instance->sendEventLogMessage( *m_pTeri->getPlayers().begin()->second, *instance, 2096, { 1585, 1588 } );
      if( wave.source == 4240164 && !m_pTeri->getPlayers().empty() )
        if( auto instance = m_pTeri->getAsInstanceContent() )
          instance->sendEventLogMessage( *m_pTeri->getPlayers().begin()->second, *instance, 1582 );
      if( pCaptive )
        restrain( pCaptive, getBNpc( wave.layouts.front() ), wave.captiveStatus );
      m_waveDeadline = wave.deadlineMs ? time + wave.deadlineMs : 0;
      m_nextConsume = time + wave.consumeDelayMs;
      if( wave.exposePart && !wave.protectors.empty() )
      {
        // The child is already published. Restore the mesh on every cycle.
        for( auto layout : wave.protectors )
          if( auto part = getBNpc( layout ) )
            pSource->setPartState( *part, Entity::BNpc::PartState::Visible );
        if( !wave.regeneratePart )
        {
          m_partFlags = ( Entity::Untargetable | Entity::Immobile ) & ~pSource->getFlags();
          pSource->setFlag( m_partFlags );
        }
      }
      if( wave.source == 70001302 )
        m_ledgeStart = time;
      if( ( wave.source == 70001303 || wave.source == 70002926 ) && !wave.protectors.empty() )
      {
        // Batraal aims Desolation and Ferdiad channels Wild Card from a fixed position.
        m_partFlags = ( Entity::AutoAttackDisabled | Entity::Immobile ) & ~pSource->getFlags();
        pSource->setFlag( m_partFlags );
        m_actionStates.clear();
      }
      if( !wave.protectors.empty() )
        pSource->setInvincibilityType( Common::InvincibilityIgnoreDamage );
      else if( wave.source == 4509150 )
        pSource->setInvincibilityType( Common::InvincibilityStayAlive );
      else if( !crystalVeil && !holdAfter( *pSource, m_nextWave + 1 ) )
        pSource->setInvincibilityType( Common::InvincibilityNone );
      ++m_nextWave;
    }
  }

  void Encounter::assistParticipants()
  {
    // A linked encounter may also own friendly equipment. Neither borrow
    // its target nor make it inherit the enemy pack's hate list.
    Entity::CharaPtr pTarget;
    for( const auto& actor : m_definition.participants )
    {
      auto pMember = getBNpc( actor.layoutId );
      if( !pMember || pMember->getBNpcType() == Common::Friendly || !pMember->isAlive() || pMember->hasFlag( Entity::Untargetable ) )
        continue;
      pTarget = pMember->hateListGetHighest();
      if( pTarget && pTarget->isAlive() )
        break;
    }
    if( !pTarget || !pTarget->isAlive() )
      return;

    for( const auto& [ id, pMember ] : m_bnpcs )
      if( pMember->getBNpcType() != Common::Friendly && pMember->isAlive() &&
          !pMember->hasFlag( Entity::Untargetable ) && !pMember->hateListGetHighest() )
        engageAdd( *pMember, pTarget );
  }

  bool Encounter::isSpawnedParticipant( const Entity::BNpc& actor ) const
  {
    if( actor.getTerritoryId() != m_pTeri->getGuId() )
      return false;
    const auto slot = m_spawnSlots.find( { actor.getTriggerOwnerId(), actor.getLayoutId() } );
    return slot != m_spawnSlots.end() &&
           std::find( slot->second.begin(), slot->second.end(), actor.getId() ) != slot->second.end();
  }

  bool Encounter::isPriorityTarget( const Entity::BNpc& actor ) const
  {
    const auto layout = actor.getLayoutId();
    if( m_status != EncounterStatus::ACTIVE || !actor.isAlive() ||
        ( getBNpc( layout ).get() != &actor && !isSpawnedParticipant( actor ) ) ||
        actor.hasFlag( Entity::Untargetable ) )
      return false;

    if( ( m_pTeri->getTerritoryTypeId() == 350 ||
          ( m_pTeri->getTerritoryTypeId() == 387 && actor.getBNpcBaseId() == 3280 ) ) && actor.hasFlag( Entity::StayAlive ) )
      return actor.getHp() > 1;
    if( actor.getInvincibilityType() != Common::InvincibilityNone )
      return false;
    if( m_qarnHard && qarnPriority( actor ) )
      return true;
    if( m_prisonLayout )
      return layout == m_prisonLayout;
    // A crawling sergeant can immobilize a player. Clear it before the ordinary pirates.
    if( m_pTeri->getTerritoryTypeId() == 160 && actor.getBNpcBaseId() == 2288 )
      for( const auto& [ id, mob ] : m_bnpcs )
        if( mob->getBNpcBaseId() == 2289 && mob->isAlive() )
          return false;
    for( const auto& participant : m_definition.participants )
      if( participant.layoutId == layout && participant.priorityTarget )
        return true;

    if( !m_nextWave )
      return false;

    const auto& wave = m_definition.waves[ m_nextWave - 1 ];
    if( std::find( wave.protectors.begin(), wave.protectors.end(), layout ) == wave.protectors.end() )
      return false;

    auto pSource = getBNpc( wave.source );
    return pSource && pSource->isAlive() && pSource->getInvincibilityType() == Common::InvincibilityIgnoreDamage;
  }

  bool Encounter::isCaptive( const Entity::Chara& actor ) const
  {
    return m_status == EncounterStatus::ACTIVE && m_pCaptive.lock().get() == &actor;
  }

  bool Encounter::outsidePlatform( const Common::Vector3& pos ) const
  {
    // The warning ring is still floor until Geocrush lands.
    if( !m_arenaRadius || m_status != EncounterStatus::ACTIVE )
      return false;
    const auto offset = pos - m_position;
    return offset.x * offset.x + offset.z * offset.z > m_arenaRadius * m_arenaRadius;
  }

  bool Encounter::belowPlatform( const Common::Vector3& pos ) const
  {
    // The rim is irregular. Only a drop below the deck confirms a fall.
    return m_arenaRadius && m_status == EncounterStatus::ACTIVE && pos.y < m_position.y - 3.f;
  }

  std::shared_ptr< Encounter > Encounter::activePlatform( const Entity::Chara& actor )
  {
    auto zone = Common::Service< Manager::TerritoryMgr >::ref().getTerritoryByGuId( actor.getTerritoryId() );
    auto instance = zone ? zone->getAsInstanceContent() : nullptr;
    if( !instance )
      return nullptr;
    if( auto controller = instance->getControllerEncounter(); controller && controller->hasPlatform() )
      return controller;
    for( const auto& [ name, fight ] : instance->getEncounters() )
      if( fight && fight->hasPlatform() )
        return fight;
    return nullptr;
  }

  float Encounter::getSafeRadius() const
  {
    if( m_status != EncounterStatus::ACTIVE )
      return 0.f;

    if( m_definition.key == "Garuda" )
    {
      // Stay in the eye between pulses. Before the storm, allow the full
      // arena search for cover when a tank starts at the opposite edge.
      if( getBNpc( 4246419 ) )
        return 11.f;
      if( auto boss = getBNpc( 4246177 ) )
        if( auto cast = boss->getCurrentAction(); cast && ( cast->getId() == 661 || cast->getId() == 667 ) )
          return 20.f;
    }

    // Leave room to dodge the crossing flybys and regroup away from the
    // perimeter walls. Isgebind lands on the tank after the ice volleys.
    if( m_definition.key == "Isgebind" && m_pTeri->getTerritoryTypeId() == 168 )
      return 18.f;

    if( m_pTeri->getTerritoryTypeId() == 363 && m_definition.key == "Diabolos" )
      return 21.5f;

    if( m_pTeri->getTerritoryTypeId() == 367 )
      return m_definition.position2.x - 3.f;

    // The lower walkway around the raised gladiator ring breaks sight to the healer.
    if( m_definition.key == "MumuepoTheBeholden" && m_pTeri->getTerritoryTypeId() == 360 )
      return 18.5f;

    // Plan for an announced collapse before the lethal boundary takes effect.
    if( m_landingAt || m_arenaRadius )
      return m_landingAt ? m_pendingRadius : m_arenaRadius;
    // Start steering during the countdown. A ranged companion can otherwise
    // step through the entrance just before the barrier becomes solid.
    if( m_definition.hasLockout && m_definition.shape == EncounterShape::CYLINDER )
      return std::max( 1.f, m_definition.position2.x - 3.f );
    return 0.f;
  }

  const Common::Vector3& Encounter::getArenaCenter() const
  {
    return hasPolygonArena() ? m_hull.anchor : m_position;
  }

  PartyInstruction Encounter::getPartyInstruction( const Entity::BNpc& actor, uint32_t actionId ) const
  {
    if( m_status != EncounterStatus::ACTIVE || getBNpc( actor.getLayoutId() ).get() != &actor )
      return {};

    const auto rules = m_definition.actions.find( actor.getBNpcNameId() );
    if( rules != m_definition.actions.end() )
    {
      for( const auto& rule : rules->second )
        if( std::find( rule.rotation.begin(), rule.rotation.end(), actionId ) != rule.rotation.end() )
          return rule.party;
    }
    return {};
  }

  void Encounter::jump( Entity::BNpc& boss, uint64_t time, uint32_t duration, uint32_t takeoff,
                        uint32_t landing, const EncounterAction* collapse )
  {
    if( auto cast = boss.getCurrentAction() )
    {
      cast->interrupt();
      boss.setCurrentAction( nullptr );
    }
    auto& flight = m_jump;
    flight = {};
    flight.actor = boss.getLayoutId();
    flight.takeoff = takeoff;
    flight.landing = landing;
    flight.invincibility = boss.getInvincibilityType();
    flight.flags = ( Entity::Untargetable | Entity::AutoAttackDisabled | Entity::Immobile |
                     Entity::TurningDisabled ) & ~boss.getFlags();
    boss.setFlag( flight.flags );
    boss.setInvincibilityType( Common::InvincibilityIgnoreDamage );

    if( collapse )
    {
      flight.cast = collapse->rotation.front();
      flight.potency = collapse->fallbackPotency;
      flight.radius = collapse->arenaRadius;
      flight.castTime = duration;
      flight.launchAt = time;
    }
    else
    {
      // The heart shatters before Titan jumps. The last 2.5 seconds of the
      // intermission are spent landing and bracing for Earthen Fury.
      flight.launchAt = time + std::min( duration / 4, 1700u );
      flight.touchdownAt = time + duration - std::min( duration / 3, 2500u );
      flight.resumeAt = time + duration;
    }
    updateJump( time );
  }

  void Encounter::updateJump( uint64_t time )
  {
    auto& flight = m_jump;
    auto boss = getBNpc( flight.actor );
    if( !boss || !boss->isAlive() )
    {
      flight = {};
      return;
    }
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    auto control = [&]( uint16_t type, uint32_t value ) {
      Network::Util::Packet::sendActorControl( boss->getInRangePlayerIds(), boss->getId(), type, value );
    };
    if( flight.takeoff && time >= flight.launchAt )
    {
      // On model 306, mon_sp011 (1440) blends back to idle mid-lift.
      // The paired warp timelines play the full leap and hold Titan offscreen.
      if( flight.takeoff == 654 )
        control( Network::ActorControl::PlayCharacterActionTimeline, 4609 );
      else
        actions.handleTargetedAction( *boss, flight.takeoff, boss->getId(), 0 );
      flight.takeoff = 0;
      flight.moveAt = time + 700;
    }
    // Keep the existing actor and claim. Suppress new spawns and movement
    // after lift-off without interrupting the held pose with a hide clip.
    if( flight.moveAt && time + 100 >= flight.moveAt && !boss->hasFlag( Entity::Invisible ) )
      boss->setFlag( Entity::Invisible );
    if( flight.moveAt && time >= flight.moveAt )
    {
      boss->warpTo( m_position );
      flight.moveAt = 0;
    }
    if( flight.cast && !flight.touchdownAt && time >= flight.launchAt + 3000 )
    {
      actions.handleTargetedAction( *boss, flight.cast, boss->getId(), 0, flight.potency );
      m_pendingRadius = flight.radius;
      m_landingAt = flight.touchdownAt = time + flight.castTime;
    }
    // Release warp_start just before Geocrush takes over the descent.
    // After the heart breaks, warp_end itself supplies the landing.
    if( flight.touchdownAt && flight.landing == 655 && !flight.revealQueued && time + 80 >= flight.touchdownAt )
    {
      control( Network::ActorControl::PlayCharacterActionTimeline, 4610 );
      flight.revealQueued = true;
    }
    if( flight.touchdownAt && time >= flight.touchdownAt )
    {
      // The NPC clock may complete Geocrush a tick after the director.
      if( boss->getCurrentAction() && time < flight.touchdownAt + 500 )
        return;
      boss->removeFlag( Entity::Invisible );
      if( !flight.cast && flight.landing && !flight.revealQueued )
        actions.handleTargetedAction( *boss, flight.landing, boss->getId(), 0 );
      if( flight.cast )
      {
        m_arenaRadius = m_pendingRadius;
        m_landingAt = 0;
        flight.resumeAt = time + 1700;
        boss->removeFlag( flight.flags & Entity::Untargetable );
        boss->setInvincibilityType( flight.invincibility );
      }
      flight.touchdownAt = 0;
      flight.cast = 0;
    }
    if( flight.resumeAt && time >= flight.resumeAt )
    {
      boss->removeFlag( flight.flags );
      boss->setInvincibilityType( flight.invincibility );
      flight = {};
    }
  }

  void Encounter::updateBoundary( uint64_t time )
  {
    if( ( m_status != EncounterStatus::ACTIVE && m_status != EncounterStatus::IDLE ) || m_definition.actions.empty() )
      return;

    if( m_jump.actor )
      updateJump( time );
    else if( m_landingAt && time >= m_landingAt )
    {
      m_arenaRadius = m_pendingRadius;
      m_landingAt = 0;
    }
    if( !m_landingAt && !m_jump.actor )
    {
      for( const auto& [ id, boss ] : m_bossBnpcs )
      {
        const auto rules = m_definition.actions.find( boss->getBNpcNameId() );
        if( rules == m_definition.actions.end() || !boss->isAlive() || !boss->hateListGetHighest() ||
            boss->isFacingLocked() )
          continue;
        for( const auto& rule : rules->second )
        {
          if( !rule.takeoffAction || boss->getHpPercent() > rule.hpMax ||
              ( m_arenaRadius && m_arenaRadius <= rule.arenaRadius ) )
            continue;
          auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::Action >( rule.rotation.front() );
          if( !row )
            break;
          jump( *boss, time, row->data().CastTime * 100, rule.takeoffAction, rule.landingAction, &rule );
          break;
        }
        if( m_jump.actor )
          break;
      }
    }
    if( !m_arenaRadius || m_status != EncounterStatus::ACTIVE )
      return;

    // The floor also collapses under players without enmity. Virtual party
    // members have no territory cell, so take a snapshot before anyone dies.
    std::set< Entity::GameObjectPtr > occupants;
    for( const auto& [ id, player ] : m_pTeri->getPlayers() )
    {
      occupants.insert( player );
      OfflineParty::addActionTargets( *player, occupants, false, false );
    }
    for( const auto& actor : occupants )
    {
      auto player = actor->getAsPlayer();
      if( !player || !player->isAlive() || player->getTerritoryId() != m_pTeri->getGuId() )
        continue;
      // Only virtual party members lack client collision and gravity. Their
      // navmesh still contains the original floor after Geocrush.
      if( OfflineParty::isCompanion( player->getId() ) && outsidePlatform( player->getPos() ) )
        OfflineParty::fall( *player, time, 8.f * std::min< uint64_t >( time - m_lastTick, 100 ) / 1000.f );
      if( belowPlatform( player->getPos() ) )
        player->die();
    }
  }

  // Normal Titan casts 644 once. Two independent 973 circles snapshot different
  // party members at the same instant and resolve half a second after his cast.
  static bool castWeight( Entity::BNpc& titan, Entity::Chara& first, const EncounterAction& rule,
                          Manager::ActionMgr& actions )
  {
    auto primary = titan.getSubActor( "Weight1" );
    auto secondary = titan.getSubActor( "Weight2" );
    if( !primary || !secondary || !primary->actorId || !secondary->actorId ||
        primary->actorId == secondary->actorId || primary->pAction || secondary->pAction ||
        !actions.handleTargetedAction( titan, 644, titan.getId(), 0 ) )
      return false;
    auto mark = [&]( Entity::SubActor& circle, const Entity::Chara& target ) {
      circle.pos = target.getPos();
      return actions.handleSubActorAction( titan, circle, 973, 0, circle.pos, rule.fallbackPotency );
    };
    auto second = randomParticipant( titan, [&]( const auto& player ) {
      return player->getId() != first.getId() && !player->hasStatusEffect( 292 ) &&
             Common::Util::distance( titan.getPos(), player->getPos() ) <= rule.range + titan.getRadius() + player->getRadius();
    } );
    if( !mark( *primary, first ) || ( second && !mark( *secondary, *second ) ) )
    {
      titan.cancelSubActors();
      if( auto cast = titan.getCurrentAction() )
        cast->interrupt();
      return false;
    }
    return true;
  }

  void Encounter::updateCuttersCry( uint64_t time )
  {
    if( auto& cast = m_pheromones )
    {
      auto marshal = getBNpc( 4272313 );
      if( !marshal || !marshal->isAlive() || cast->isInterrupted() )
        cast.reset();
      else if( marshal->getCurrentAction() != cast )
      {
        cast.reset();
        // Soldiers first reach the party about 24 s after the Marshal appears.
        m_reinforcementsAt = time + 12000;
      }
    }
    if( m_reinforcementsAt && time >= m_reinforcementsAt )
    {
      m_reinforcementsAt = 0;
      auto princess = getBNpc( 4272307 );
      if( princess && princess->isAlive() )
      {
        auto target = princess->hateListGetHighest();
        notifyEvent( "FormicPheromones", target );
        // The layout contains a single Soldier template for the three spawns.
        TimepointDataBNpcSpawner soldiers;
        soldiers.m_layoutId = 4272315;
        soldiers.m_count = soldiers.m_maxCount = 2;
        soldiers.m_offsets = { { -2.f, 0.f, 0.f }, { 2.f, 0.f, 0.f } };
        spawnWave( princess, soldiers );
      }
    }

    if( !m_chorusAt )
      return;
    auto orb = getBNpc( 4272333 );
    auto chimera = getBNpc( 4090098 );
    if( orb && chimera && chimera->isAlive() && time < m_chorusAt )
    {
      if( auto target = m_chorusTarget.lock(); target && time >= m_orbMoveAt )
      {
        m_orbMoveAt = time + 200;
        if( target->isAlive() && target->getTerritoryId() == m_pTeri->getGuId() && isPositionInside( target->getPos() ) )
        {
          const auto distance = Common::Util::distance( orb->getPos(), target->getPos() );
          if( distance > 0.1f )
          {
            orb->setPos( orb->getPos() + ( target->getPos() - orb->getPos() ) * std::min( 1.f, 0.5f / distance ), false );
            orb->sendPositionUpdate( time );
          }
        }
      }
      return;
    }
    if( orb && chimera && chimera->isAlive() && m_orbMoveAt )
    {
      if( !Common::Service< World::Manager::ActionMgr >::ref().handleTargetedAction( *orb, 1108, orb->getId(), 0, 150 ) )
        Logger::error( "Cacophony failed to cast Chaotic Chorus" );
      // Keep the source in the zone until the delayed action results arrive.
      m_orbMoveAt = 0;
      m_chorusTarget.reset();
      m_chorusAt = time + 2000;
      return;
    }
    if( orb )
    {
      removeBNpc( 4272333 );
      m_pTeri->removeActor( orb );
    }
    m_chorusAt = 0;
    m_chorusTarget.reset();
  }

  void Encounter::updateAmdapor()
  {
    auto cast = m_amdaporCast;
    auto source = cast ? cast->getSourceChara() : nullptr;
    if( source && source->isAlive() && source->getCurrentAction() == cast )
      return;
    m_amdaporCast.reset();
    const bool completed = source && source->isAlive() && !cast->isInterrupted();
    if( auto boss = getBNpc( 3995259 ); boss && boss->hasFlag( Entity::Untargetable ) )
    {
      // A quick kill can remove the priest before Void Call finishes.
      auto priest = getBNpc( 4270171 );
      if( !completed && priest && priest->isAlive() )
        return;
      boss->removeFlag( Entity::Untargetable | Entity::Invisible | Entity::Immobile );
      if( priest && priest->hateListGetHighest() )
        engageAdd( *boss, priest->hateListGetHighest() );
    }
    else if( completed && cast->getId() == 1047 )
    {
      // Repel advances one control point. Translate the three lane
      // origins by the same amount to keep their offsets from the wall.
      const auto route = m_pTeri->getServerPathPoints( 4246719 );
      auto wall = getBNpc( 3995506 );
      if( !wall || route.size() < 2 )
        return;
      const auto pos = wall->getPos();
      const auto current = std::min_element( route.begin(), route.end(), [ & ]( const auto& a, const auto& b ) {
        return Common::Util::distance( pos, a ) < Common::Util::distance( pos, b );
      } );
      if( std::next( current ) == route.end() )
        return;
      const auto delta = *std::next( current ) - pos;
      for( auto layout : { 3995506u, 4265066u, 4306240u, 4306242u } )
        if( auto part = getBNpc( layout ) )
        {
          part->setPos( part->getPos() + delta, false );
          part->sendPositionUpdate( Common::Util::getTimeMs() );
        }
    }
    else if( completed && cast->getId() == 1074 && !getBNpc( 4248828 ) )
      spawnParticipant( 4248828, 0, 0, 0, nullptr, 0.f, source->getAsBNpc()->hateListGetHighest() );
  }

  void Encounter::setBroodRage( Entity::BNpcPtr zu, unsigned stacks )
  {
    m_pharos.rage = stacks;
    if( !stacks )
    {
      zu->removeSingleStatusEffectById( 372 );
      m_pharos.decayAt = 0;
      return;
    }
    // The client shows at most 16 stacks even when more eggs break.
    const auto visible = std::min( stacks, 16u );
    auto rage = zu->getStatusEffectById( 372 );
    if( !rage )
    {
      rage = StatusEffect::make_StatusEffect( 372, zu, zu, 0, 3000 );
      rage->setFlag( static_cast< uint32_t >( Common::StatusEffectFlag::BuffCategory ) |
                     static_cast< uint32_t >( Common::StatusEffectFlag::RemoveOnDeath ) );
    }
    rage->setParam( visible );
    rage->setModifier( Common::ParamModifier::DamageDealtPercent, 2 * visible );
    if( zu->hasStatusEffect( 372 ) )
      zu->sendStatusEffectUpdate();
    else
      zu->addStatusEffect( rage );
  }

  void Encounter::releaseSergeants( bool all )
  {
    for( auto it = m_pharos.grips.begin(); it != m_pharos.grips.end(); )
    {
      auto sergeant = m_pTeri->getActiveBNpcByEntityId( it->first );
      auto victim = it->second.lock();
      if( !all && sergeant && sergeant->isAlive() && victim && victim->isAlive() &&
          victim->getTerritoryId() == m_pTeri->getGuId() )
      {
        ++it;
        continue;
      }
      if( victim )
        victim->removeSingleStatusEffectById( 378, it->first );
      it = m_pharos.grips.erase( it );
    }
  }

  void Encounter::updatePharos( uint64_t time )
  {
    if( m_pharos.decayAt && time >= m_pharos.decayAt )
    {
      if( auto zu = getBNpc( 4378134 ); zu && zu->isAlive() )
      {
        m_pharos.decayAt = time + 5000;
        setBroodRage( zu, m_pharos.rage - 1 );
      }
    }
    releaseSergeants( false );
    if( !m_pharos.special )
      return;
    auto siren = getBNpc( 4378135 );
    // Once airborne, resolve the scheduled self-cast independently of enmity.
    // Losing the tank or failing to cast must never strand Siren offscreen.
    if( siren && siren->isAlive() && !m_pharos.cast )
    {
      const auto& rules = m_definition.actions.at( siren->getBNpcNameId() );
      for( size_t i = 0; i < rules.size(); ++i )
      {
        const auto& rule = rules[ i ];
        if( rule.rotation.front() != m_pharos.special )
          continue;
        auto& state = m_actionStates[ ( static_cast< uint64_t >( siren->getId() ) << 32 ) | i ];
        if( time < state.due )
          return;
        auto origin = m_position;
        if( m_pharos.special == 1484 )
        {
          const auto route = m_pTeri->getServerPathPoints( 85017001 );
          if( route.size() < 2 )
            return;
          origin = route.front();
          m_pharos.landing = route.back();
          const auto dir = route.back() - origin;
          siren->setRot( std::atan2( dir.x, dir.z ) );
        }
        siren->warpTo( origin );
        siren->removeFlag( Entity::Invisible | Entity::Untargetable );
        siren->setInvincibilityType( Common::InvincibilityNone );
        auto& actions = Common::Service< World::Manager::ActionMgr >::ref();
        if( actions.handleTargetedAction( *siren, m_pharos.special, siren->getId(), 0, rule.fallbackPotency ) )
          m_pharos.cast = siren->getCurrentAction();
        state.due = time + rule.cooldownMs;
        break;
      }
    }
    if( siren && m_pharos.cast && siren->getCurrentAction() == m_pharos.cast )
      return;
    if( siren && siren->isAlive() )
    {
      if( m_pharos.special == 1484 && m_pharos.cast && !m_pharos.cast->isInterrupted() )
        siren->warpTo( m_pharos.landing );
      siren->removeFlag( Entity::Immobile | Entity::TurningDisabled | Entity::AutoAttackDisabled );
    }
    m_pharos.special = 0;
    m_pharos.cast.reset();
  }

  void Encounter::updateActions( uint64_t time )
  {
    if( m_definition.actions.empty() || time < m_nextActionUpdate )
      return;

    const bool quest = m_definition.ambient && m_pTeri->getAsQuestBattle();
    // Warp only after iterating the players' visibility sets.
    std::vector< std::tuple< Entity::BNpcPtr, Entity::CharaPtr, uint32_t > > moves;
    // Resolve Tumult and the 3.2 s Water and Thunder intervals without rounding to half seconds.
    const bool navel = m_definition.key == "Titan" && m_pTeri->getTerritoryTypeId() == 206;
    const bool howlingEye = m_definition.key == "Garuda" && m_pTeri->getTerritoryTypeId() == 208;
    const bool tamTara = m_pTeri->getTerritoryTypeId() == 164;
    const bool copperbellSprites = m_definition.key == "Mines" && m_pTeri->getTerritoryTypeId() == 161;
    const bool totoRak = m_pTeri->getTerritoryTypeId() == 169;
    const bool haukke = m_pTeri->getTerritoryTypeId() == 166;
    const bool brayflox = m_pTeri->getTerritoryTypeId() == 158;
    const bool qarn = m_pTeri->getTerritoryTypeId() == 163;
    const bool darkhold = m_pTeri->getTerritoryTypeId() == 171;
    const bool stoneVigil = m_pTeri->getTerritoryTypeId() == 168;
    // The new HP band can become eligible on the same tick as takeoff.
    // Isgebind's ground timers start after recovery, never during the flyby.
    if( stoneVigil && m_definition.key == "Isgebind" )
    {
      if( auto dragon = getBNpc( 4001014 ); dragon && dragon->hasFlag( Entity::Untargetable ) )
      {
        m_actionStates.clear();
        return;
      }
    }
    const bool cuttersCry = m_pTeri->getTerritoryTypeId() == 170;
    if( cuttersCry )
      updateCuttersCry( time );
    const bool praetorium = m_pTeri->getTerritoryTypeId() == 224;
    const bool castrum = m_pTeri->getTerritoryTypeId() == 217;
    const bool palace = m_pTeri->getTerritoryTypeId() == 159;
    const bool amdapor = m_pTeri->getTerritoryTypeId() == 167;
    const bool pharos = m_pTeri->getTerritoryTypeId() == 160;
    const bool copperbellHard = m_pTeri->getTerritoryTypeId() == 349;
    const bool manorHard = m_pTeri->getTerritoryTypeId() == 350;
    const bool snowcloak = m_pTeri->getTerritoryTypeId() == 371;
    const bool vigilHard = m_pTeri->getTerritoryTypeId() == 365;
    const bool deepcroftHard = m_pTeri->getTerritoryTypeId() == 373;
    const bool hullbreaker = m_pTeri->getTerritoryTypeId() == 361;
    const bool lostCity = m_pTeri->getTerritoryTypeId() == 363;
    const bool halatali = m_pTeri->getTerritoryTypeId() == 360;
    m_nextActionUpdate = time + ( snowcloak || vigilHard || deepcroftHard || hullbreaker || lostCity || halatali || manorHard || copperbellHard || pharos || amdapor || palace || navel || howlingEye || tamTara || copperbellSprites || totoRak || haukke || brayflox || qarn || cuttersCry || stoneVigil || darkhold || castrum || praetorium ? 100 : 500 );
    std::set< uint32_t > processed;
    auto& actionMgr = Common::Service< World::Manager::ActionMgr >::ref();
    for( const auto& [ id, pPlayer ] : m_pTeri->getPlayers() )
    {
      for( const auto& pActor : pPlayer->getInRangeActors() )
      {
        auto pEnemy = pActor->getAsBNpc();
        if( !pEnemy || !pEnemy->isAlive() ||
            ( pEnemy->getState() != Entity::BNpcState::Combat && !( quest && pPlayer->isInCombat() ) ) ||
            m_staggerUntil.count( pEnemy->getLayoutId() ) ||
            ( pEnemy->getLayoutId() == 70002926 && m_nextWave > m_completedWaves &&
              !m_definition.waves[ m_nextWave - 1 ].protectors.empty() ) ||
            ( pEnemy->getLayoutId() == 4599073 && m_bray.start ) ||
            ( manorHard && ( ( pEnemy->getLayoutId() == 4509150 && m_consumingLayout ) ||
                              ( pEnemy->hasFlag( Entity::StayAlive ) && pEnemy->getHp() <= 1 ) ) ) ||
            // Chudo-Yudo remains targetable while running to the wall for Swinge.
            ( pEnemy->getLayoutId() == 4000969 && pEnemy->hasFlag( Entity::TurningDisabled ) ) ||
            ( pEnemy->getLayoutId() == 4246177 && pEnemy->hasFlag( Entity::TurningDisabled ) ) ||
            pEnemy->hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) ||
            ( !m_definition.ambient && !m_definition.fate.id && getBNpc( pEnemy->getLayoutId() ) != pEnemy &&
              !( cuttersCry && isSpawnedParticipant( *pEnemy ) ) ) ||
            pEnemy->getFateId() != m_definition.fate.id ||
            // The dragon outside Koshchei's window casts Snowfall but can
            // only be driven away by its matching Bertha.
            ( pEnemy->hasFlag( Entity::Untargetable ) &&
              !( copperbellHard && ( pEnemy->getBNpcBaseId() == 2383 || pEnemy->getBNpcBaseId() == 2384 ) ) &&
              !( amdapor && pEnemy->getBNpcBaseId() == 410 ) &&
              // The invisible Ultima and Lahabrea helpers cast independently of their bosses.
              !( praetorium && ( pEnemy->getLayoutId() == 4323731 || pEnemy->getLayoutId() == 4311177 ||
                                 pEnemy->getLayoutId() == 4334406 || pEnemy->getLayoutId() == 4311512 ||
                                 pEnemy->getLayoutId() == 4331588 || pEnemy->getLayoutId() == 4335326 ) ) &&
              !( darkhold && ( pEnemy->getBNpcBaseId() == 1545 || pEnemy->getBNpcBaseId() == 1716 ) ) &&
              !( pEnemy->getTerritoryTypeId() == 168 && pEnemy->getBNpcBaseId() == 1456 ) &&
              !( m_partFlags && m_nextWave > m_completedWaves && m_definition.waves[ m_nextWave - 1 ].source == pEnemy->getLayoutId() ) ) ||
            pEnemy->getCurrentAction() || pEnemy->isFacingLocked() )
          continue;

        auto rules = m_definition.actions.find( pEnemy->getBNpcNameId() );
        // An instant action must not open another turn for every nearby player.
        if( rules == m_definition.actions.end() || !processed.insert( pEnemy->getId() ).second )
          continue;
        // Invisible helpers and stationary bits can lose the tank they inherited.
        // Follow the boss's live threat list for the entire mechanic.
        Entity::BNpcPtr owner;
        if( amdapor && pEnemy->getBNpcBaseId() == 410 )
          owner = getBNpc( 3995506 );
        if( praetorium && ( pEnemy->hasFlag( Entity::Untargetable ) || pEnemy->getBNpcBaseId() == 2037 ) )
          owner = getBNpc( m_definition.participants.front().layoutId );
        auto pHighest = ( owner ? owner : pEnemy )->hateListGetHighest();
        const bool engaged = pEnemy->getState() == Entity::BNpcState::Combat && pHighest && pHighest->isAlive() &&
                             ( pEnemy->getCanSwapTarget() || pEnemy->getTargetId() == pHighest->getId() );
        if( !engaged && !quest )
          continue;

        for( size_t index = 0; index < rules->second.size(); ++index )
        {
          const auto& rule = rules->second[ index ];
          const bool support = rule.includePlayer || !rule.allyBases.empty();
          // A quest healer can assist a combatant without acquiring personal enmity.
          if( ( !engaged && !support ) || ( ( rule.npcSkill || support ) &&
              ( !quest || getBNpc( pEnemy->getLayoutId() ) != pEnemy ) ) )
            continue;
          if( darkhold )
          {
            const auto action = rule.rotation.front();
            if( pEnemy->getLayoutId() == 70001303 && m_completedWaves < 3 &&
                ( action == 958 ) != ( m_nextWave > m_completedWaves ) )
              continue;
            // Each ledge opens with Firewater. Boulderdash replaces it for
            // about 42 seconds, while Taulurd sticks to Straight Punch.
            if( m_ledgeStart && time >= m_ledgeStart )
            {
              const auto elapsed = time - m_ledgeStart;
              const auto offset = pEnemy->getBNpcBaseId() == 1545 ? ( pEnemy->getLayoutId() - 70001304 ) * 1200 : 0u;
              const bool throwing = elapsed >= 9200 && elapsed < 51500 + offset;
              if( ( throwing && ( action == 1124 || action == 1125 || action == 1115 ) ) ||
                  ( action == 1121 && elapsed >= 51500 ) )
                continue;
            }
          }
          if( rule.baseId && rule.baseId != pEnemy->getBNpcBaseId() )
            continue;
          if( ( m_definition.fate.id == 505 || m_definition.fate.id == 506 ) && rule.rotation.front() == 772 )
            continue; // Charybdis uses independent helpers, including while Behemoth casts Trounce.
          if( amdapor && pEnemy->getBNpcBaseId() == 410 &&
              ( pEnemy->getLayoutId() == 4265066 ) != ( rule.rotation.front() == 1045 ) )
            continue;
          // A supporting part can outlive its wave. Only its actual parent
          // may use the skill, and its initial delay starts at exposure.
          if( rule.requiresPart )
          {
            auto part = getBNpc( rule.requiresPart );
            if( !part || !part->isAlive() || part->getPartParentId() != pEnemy->getId() )
              continue;
          }
          // Regenerating parts replay their spawn wave, but their opener only runs once.
          const auto actionWave = m_partRegenerated ? 1u : m_completedWaves;
          if( rule.afterConsume || actionWave < rule.afterWave || rule.takeoffAction || ( rule.arenaRadius && m_landingAt ) ||
              ( rule.untilWave && actionWave >= rule.untilWave ) || ( rule.prisonLayout && m_prisonLayout ) )
            continue;
          // Avoid starting the world boss finishers or the spread up to a full percent early.
          const auto fateId = m_definition.fate.id;
          const bool steelReign = fateId >= 196 && fateId <= 207 && pEnemy->getBNpcNameId() == 887;
          const auto hpPercent = ( steelReign || fateId == 506 ) && pEnemy->getMaxHp()
              ? ( 100ULL * pEnemy->getHp() + pEnemy->getMaxHp() - 1 ) / pEnemy->getMaxHp()
              : pEnemy->getHpPercent();
          if( hpPercent < rule.hpMin || hpPercent > rule.hpMax )
            continue;
          auto& state = m_actionStates[ ( static_cast< uint64_t >( pEnemy->getId() ) << 32 ) | index ];
          if( rule.afterAction )
          {
            // A setup cast arms only this actor's follow-up. Stuns, interrupted casts
            // and missed windows must not release an attack on the next wave.
            if( !state.triggerAt )
              continue;
            if( time > state.triggerAt + 10000 || ( state.triggerCast && state.triggerCast->isInterrupted() ) )
            {
              state.triggerAt = 0;
              state.triggerCast.reset();
              continue;
            }
            if( time < state.triggerAt )
              continue;
          }
          if( !rule.assistBases.empty() && state.triggerAt && time >= state.triggerAt )
          {
            // Wave scripts own the summoned actors and their defeat requirements.
            // Have the live helpers assist their summoner without spawning a second copy.
            const bool cancelled = state.triggerCast && state.triggerCast->isInterrupted();
            bool assisted = false;
            if( !cancelled && time <= state.triggerAt + 30000 )
              for( const auto& [ layout, helper ] : m_bnpcs )
              {
                if( !helper || helper == pEnemy || !helper->isAlive() || !pEnemy->isFriendly( *helper ) ||
                    helper->hasFlag( Entity::Untargetable ) || !helper->isHostile( *pHighest ) ||
                    std::find( rule.assistBases.begin(), rule.assistBases.end(), helper->getBNpcBaseId() ) == rule.assistBases.end() )
                  continue;
                if( !helper->hateListHasActor( pHighest ) )
                  helper->aggro( pHighest );
                assisted = true;
              }
            if( assisted || cancelled || time > state.triggerAt + 30000 )
            {
              state.triggerCast.reset();
              state.triggerAt = 0;
            }
          }
          // Chimera can repeat a voice or breath. Pick once per cast, including
          // the opener, and keep that choice through range and casting retries.
          const bool randomChimera = cuttersCry && pEnemy->getLayoutId() == 4090098 && rule.rotation.size() > 1;
          const auto pickChimera = [ & ] {
            auto& rng = Common::Service< Common::Random::RNGMgr >::ref();
            return rng.getRandGenerator< size_t >( 0, rule.rotation.size() - 1 ).next();
          };
          if( !state.due )
          {
            if( randomChimera )
              state.index = pickChimera();
            state.due = time + rule.initialDelayMs.value_or( rule.once ? 0u : rule.cooldownMs / 2 );
            // Flying Frenzy is armed when egg deaths bring Brood Rage to 16.
            if( pharos && rule.rotation.front() == 1489 )
              state.due = UINT64_MAX;
            if( darkhold && pEnemy->getBNpcBaseId() == 1545 )
              state.due += ( pEnemy->getLayoutId() - 70001304 ) * 1200;
          }
          if( steelReign && rule.rotation.front() == 778 && !m_gungnir.triple && hpPercent <= 40 )
          {
            // Latch the phase once and keep the pending wave's cast snapshot.
            // The cast guard below holds this wave until the original impact resolves.
            m_gungnir.triple = true;
            state.due = time;
          }
          if( pharos && pEnemy->getLayoutId() == 4378135 )
          {
            const auto action = rule.rotation.front();
            // Keep the logged cast start. The party sees a disappearance before the telegraph.
            if( ( action == 1487 || action == 1484 ) && time + 4000 >= state.due )
            {
              m_pharos.special = action;
              pEnemy->setFlag( Entity::Untargetable | Entity::Invisible | Entity::Immobile |
                               Entity::TurningDisabled | Entity::AutoAttackDisabled );
              pEnemy->setInvincibilityType( Common::InvincibilityIgnoreDamage );
              break;
            }
          }
          if( time < state.due )
            continue;
          if( pharos && pEnemy->getBNpcBaseId() == 2292 )
          {
            const auto action = rule.rotation.front();
            if( action == 1489 && m_pharos.rage < 16 )
              continue;
            if( pEnemy->hasStatusEffect( 412 ) != ( action == 1494 || action == 1495 ) )
              continue;
          }
          if( palace )
          {
            const auto action = rule.rotation[ state.index ];
            // Whetstone replaces a regular slash with the sharpened strike.
            if( ( action == 419 || action == 945 ) && ( action == 945 ) != pEnemy->hasStatusEffect( 211 ) )
              continue;
            // Only a lethal hit triggers Rancor Release, even below one percent.
            if( pEnemy->getBNpcBaseId() == 931 && ( action == 949 ) != ( pEnemy->getHp() == 1 ) )
              continue;
          }
          const auto inRange = [ & ]( const auto& pActor ) {
            return Common::Util::distance( pEnemy->getPos(), pActor->getPos() ) <=
                   rule.range + pEnemy->getRadius() + pActor->getRadius();
          };
          auto pTarget = rule.randomPlayer ? randomParticipant( owner ? *owner : *pEnemy, [&]( const auto& candidate ) {
            return inRange( candidate ) && !isCaptive( *candidate ) &&
                   ( !cuttersCry || isPositionInside( candidate->getPos() ) ) &&
                   ( rule.rotation[ state.index ] != 650 || candidate != pHighest ) &&
                   ( !lostCity || rule.rotation[ state.index ] != 1845 || candidate != pHighest ) &&
                   ( !rule.prisonLayout || ( candidate != pHighest && !candidate->hasStatusEffect( rule.captiveStatus ) ) );
          } ) : pHighest;
          if( support )
          {
            pTarget.reset();
            auto consider = [&]( const Entity::CharaPtr& ally ) {
              if( !ally || !ally->isAlive() || !pEnemy->isFriendly( *ally ) || !inRange( ally ) ||
                  ally->getHpPercent() > rule.allyHpMax || ( rule.skipStatus && ally->hasStatusEffect( rule.skipStatus ) ) )
                return;
              if( !pTarget || ally->getHpPercent() < pTarget->getHpPercent() ||
                  ( ally->getHpPercent() == pTarget->getHpPercent() && ally->getId() < pTarget->getId() ) )
                pTarget = ally;
            };
            if( rule.includePlayer )
              consider( pPlayer );
            for( const auto& [ layout, ally ] : m_bnpcs )
              if( ally && !ally->hasFlag( Entity::Untargetable ) &&
                  std::find( rule.allyBases.begin(), rule.allyBases.end(), ally->getBNpcBaseId() ) != rule.allyBases.end() )
                consider( ally );
          }
          if( pharos && pEnemy->getBNpcBaseId() == 2289 && pTarget && pTarget->hasStatusEffect( 378 ) )
            continue;
          if( pharos && pEnemy->getBNpcBaseId() == 2293 )
          {
            auto linked = pEnemy->lookupTargetById( pEnemy->getChannelingTarget() );
            if( linked && linked->getAsChara() && linked->getAsChara()->isAlive() )
              pTarget = linked->getAsChara();
          }
          const bool primaryGround = pharos && ( rule.rotation.front() == 1494 || rule.rotation.front() == 1499 );
          if( pTarget && inRange( pTarget ) &&
              ( support || rule.targetSelf || primaryGround || ( rule.randomPlayer && !pEnemy->hasFlag( Entity::TurningDisabled ) ) ||
                pEnemy->isFacingTarget( *pTarget, 0.9f ) ) )
          {
            auto actionId = rule.rotation[ state.index ];
            if( actionId == 3151 && m_pTeri->getTerritoryTypeId() == 394 && pEnemy->getLayoutId() == 72002701 &&
                ( m_odinWarnAt || m_nextWave == 0 || m_completedWaves != 0 ) )
              continue;
            if( deepcroftHard && actionId == 2396 )
              if( auto power = pEnemy->getStatusEffectById( 443 ) )
                actionId = power->getParam() >= 3 ? 2350 : power->getParam() == 2 ? 2325 : 2320;
            auto pAction = Common::Service< Data::ExdData >::ref().getRow< Excel::Action >( actionId );
            if( !pAction )
              continue;
            // A 40% threshold cast is deferred until the current throw has landed.
            if( steelReign && actionId == 778 && m_gungnir.cast )
              continue;

            const auto shape = static_cast< Common::CastType >( pAction->data().EffectType );
            if( ( rule.randomPlayer || ( rule.targetSelf && ( shape == Common::CastType::Box || shape == Common::CastType::Cone ) ) ) &&
                !pEnemy->hasFlag( Entity::TurningDisabled ) )
            {
              pEnemy->face( pTarget->getPos() );
              pEnemy->sendPositionUpdate( time );
            }

            auto targetId = rule.targetSelf ? pEnemy->getId() : pTarget->getId();
            if( amdapor && actionId == 1080 )
            {
              // First awaken the megalith, then the smaller stone statue.
              const auto layout = getBNpc( 4270134 ) ? 4270132u : 4270134u;
              auto statue = getBNpc( layout );
              if( !statue )
                statue = spawnParticipant( layout, 0, 0, 0, nullptr, 0.f, pHighest );
              if( !statue )
                continue;
              // The new actor is not in the caster's range set until the next
              // territory update. Send this instantaneous visual to the actual
              // spawn so a failed target lookup cannot awaken both statues.
              Action::ActionResultBuilder revive( pEnemy, actionId, 0.f, m_pTeri->getNextActionResultId(), 0 );
              revive.setMainTarget( statue->getId() );
              revive.sendActionResults( { statue } );
              state.due = UINT64_MAX;
              break;
            }
            if( palace && actionId == 949 )
            {
              auto king = getBNpc( 4084028 );
              if( !king || !king->isAlive() )
                continue;
              targetId = king->getId();
            }
            if( hullbreaker && ( ( m_isle.thumpAt && pEnemy->getBNpcBaseId() == 2968 ) ||
                                ( m_isle.hurlAt && pEnemy->getBNpcBaseId() == 2971 ) ) )
              continue;
            if( lostCity && actionId == 1845 && ( m_prisonLayout || m_city.devourAt ) )
              continue;
            if( halatali && ( actionId == 2123 || actionId == 2124 || actionId == 120 ) )
            {
              Entity::BNpcPtr wounded;
              for( const auto& actor : pEnemy->getInRangeActors( true ) )
              {
                auto ally = actor->getAsBNpc();
                if( ally && ally->isAlive() && inRange( ally ) && pEnemy->isFriendly( *ally ) &&
                    ally->getBoundEncounterId() == pEnemy->getBoundEncounterId() &&
                    ally->getHp() < ally->getMaxHp() && ( !wounded || ally->getHpPercent() < wounded->getHpPercent() ) )
                  wounded = ally;
              }
              if( !wounded )
                continue;
              targetId = wounded->getId();
            }
            if( halatali && actionId == 2128 && m_halatali.scepter )
            {
              // Keep the last scepter position even when a quick rescue precedes the cast.
              const auto index = ( m_halatali.scepter - 1 ) % 4;
              auto scepter = m_pTeri->getAsInstanceContent()->getEObjByName(
                index ? "Thalsscepter_" + std::to_string( index ) : "Thalsscepter" );
              if( !scepter )
                continue;
              auto fury = Action::make_Action( pEnemy, actionId, 0 );
              fury->setPos( scepter->getPos() );
              if( !fury->init( rule.fallbackPotency ) || !fury->preCheck() )
                continue;
              pEnemy->setCurrentAction( fury );
              fury->start();
              state.due = time + rule.cooldownMs;
              break;
            }
            if( castrum && actionId == 120 && pEnemy->getBNpcBaseId() == 2280 )
            {
              // The Medicus can heal Rubricatus or a wounded cohort member.
              Entity::BNpcPtr wounded;
              for( const auto& [ actorId, ally ] : m_bnpcs )
                if( ally->isAlive() && inRange( ally ) && ally->getHp() < ally->getMaxHp() &&
                    ( !wounded || ally->getHpPercent() < wounded->getHpPercent() ) )
                  wounded = ally;
              if( !wounded )
                continue;
              targetId = wounded->getId();
            }
            if( manorHard && actionId == 1008 )
            {
              auto lady = getBNpc( 4509150 );
              if( !lady || !lady->isAlive() )
                continue;
              targetId = lady->getId();
            }
            const bool weight = navel && actionId == 973;
            // Use NPC effects only for scoped rules. Legacy quest actions keep their own scripts.
            const bool catalogue = rule.npcSkill || ( m_definition.fate.id && rule.baseId ) ||
                                   ( pEnemy->getTerritoryTypeId() == 332 && pEnemy->getBNpcBaseId() == 1872 ) ||
                                   ( castrum && pEnemy->getBNpcBaseId() == 1881 ) ||
                                   ( ( castrum || praetorium ) && actionId == 10 );
            const auto* effects = catalogue ? AI::EnemySkills::catalogueEffect( actionId, rule.npcSkill ) : nullptr;
            // For job skills use their data without executing player-only scripts or spending job resources.
            // Provoke already has a shared enmity script that supports NPC sources.
            if( rule.npcSkill && !effects && actionId != 18 )
              effects = Action::ActionLut::validEntryExists( actionId ) ? &Action::ActionLut::getEntry( actionId ) : &encounterSignal;
            // Sticky Tongue is a gap closer. Match the ordinary toad profile's minimum distance.
            if( m_definition.fate.id && effects && effects->drawIn &&
                Common::Util::distance( pEnemy->getPos(), pTarget->getPos() ) < 5.f )
              continue;
            if( manorHard && ( actionId == 1703 || actionId == 1705 ) )
              effects = &encounterSignal;
            const bool castStarted = weight ? castWeight( *pEnemy, *pTarget, rule, actionMgr ) :
                actionMgr.handleTargetedAction( *pEnemy, actionId, targetId, 0, rule.fallbackPotency, effects );
            if( !castStarted )
              continue;

            if( rule.npcSkill )
            {
              if( actionId == 1291 || actionId == 2262 || actionId == 4743 )
                moves.emplace_back( pEnemy, pTarget, actionId );
              const auto impact = time + pAction->data().CastTime * 100;
              state.triggerAt = rule.assistBases.empty() ? 0 : impact;
              state.triggerCast = rule.assistBases.empty() ? nullptr : pEnemy->getCurrentAction();
              for( size_t next = 0; next < rules->second.size(); ++next )
              {
                const auto& follow = rules->second[ next ];
                if( follow.afterAction != actionId || follow.baseId != rule.baseId )
                  continue;
                auto& queued = m_actionStates[ ( static_cast< uint64_t >( pEnemy->getId() ) << 32 ) | next ];
                if( queued.due == UINT64_MAX )
                  continue;
                queued.triggerAt = impact + follow.initialDelayMs.value();
                queued.due = queued.triggerAt;
                queued.triggerCast = pEnemy->getCurrentAction();
              }
            }
            if( steelReign && actionId == 778 )
              armGungnir( *pEnemy, time );
            if( m_definition.fate.id == 506 && actionId == 776 && pEnemy->getBNpcNameId() == 655 )
            {
              // Lethal burst must not skip the final meteor. Release the HP floor once it resolves.
              pEnemy->removeFlag( Entity::StayAlive );
              pEnemy->setInvincibilityType( Common::InvincibilityNone );
            }
            if( hullbreaker && actionId == 2215 )
            {
              m_isle.seized = pTarget;
              m_isle.hurlAt = time + 4200;
              auto bind = StatusEffect::make_StatusEffect( 504, pEnemy, pTarget, 4500, 3000 );
              bind->setFlag( bind->getFlag() | static_cast< uint32_t >( Common::StatusEffectFlag::LockMovement ) |
                             static_cast< uint32_t >( Common::StatusEffectFlag::LockActions ) );
              pTarget->addStatusEffect( bind );
            }
            if( lostCity )
            {
              if( actionId == 1845 )
              {
                m_city.prey = pTarget;
                m_city.inhaleAt = time + 8200;
                m_city.devourAt = time + 10200;
                pTarget->addStatusEffect( StatusEffect::make_StatusEffect( 420, pEnemy, pTarget, 11000, 3000 ) );
              }
              if( actionId == 1890 || actionId == 941 )
              {
                m_city.groundCast = pEnemy->getCurrentAction();
                m_city.groundPos = pTarget->getPos();
              }
              if( actionId == 1893 )
              {
                m_city.cast = pEnemy->getCurrentAction();
                m_city.omenAt = time;
                for( const auto& [ id, player ] : m_pTeri->getPlayers() )
                  Network::Util::Packet::sendChat( *player, Common::ChatType::SystemMessage,
                    "Ruinous Omen! Match the gates: N/E, NE/SE, S/W, SW/NW. Open the second in the last seven seconds." );
              }
              if( actionId == 1892 )
                pEnemy->addStatusEffect( StatusEffect::make_StatusEffect( 426, pEnemy, pEnemy, 22000, 3000 ) );
            }
            if( halatali )
            {
              if( actionId == 2075 || actionId == 2099 || actionId == 2127 )
              {
                if( actionId == 2127 )
                  releaseStandstill();
                m_halatali.cast = pEnemy->getCurrentAction();
                m_halatali.orbs = 0;
                if( actionId == 2075 )
                  m_halatali.device = m_pTeri->getAsInstanceContent()->getEObjByName( "Mammetactivator" );
              }
              if( actionId == 2103 || actionId == 2125 )
              {
                const bool cross = actionId == 2125;
                const auto center = pEnemy->getPos();
                for( int i = 0; i < ( cross ? 4 : 3 ); ++i )
                {
                  auto helper = pEnemy->getSubActor( ( cross ? "Cross" : "Jettatura" ) + std::to_string( i ) );
                  if( !helper )
                    continue;
                  const auto angle = pEnemy->getRot() + ( cross ? i * 1.5707963f : ( i - 1 ) * 1.0471976f );
                  helper->rot = angle;
                  helper->pos = center;
                  auto pos = cross ? center : center + Common::Vector3{ 11.f * std::sin( angle ), 0.f, 11.f * std::cos( angle ) };
                  actionMgr.handleSubActorAction( *pEnemy, *helper, cross ? 2126 : 2104, pEnemy->getId(), pos, cross ? 150 : 220 );
                }
              }
            }
            if( actionId == 2177 && pEnemy->getLayoutId() == 4598126 )
              m_bray.surge = pEnemy->getCurrentAction();
            if( manorHard && actionId == 1705 )
            {
              m_ash.guillotine = time;
              m_ash.guillotineCast = pEnemy->getCurrentAction();
            }
            if( manorHard && actionId == 1703 )
            {
              m_ash.charge = time;
              m_ash.chargeCast = pEnemy->getCurrentAction();
            }
            if( pharos && actionId == 1539 )
            {
              // A grip belongs to the sergeant, so killing it releases the victim immediately.
              auto grip = StatusEffect::make_StatusEffect( 378, pEnemy, pTarget, 0, 3000 );
              grip->setFlag( static_cast< uint32_t >( Common::StatusEffectFlag::DebuffCategory ) |
                             static_cast< uint32_t >( Common::StatusEffectFlag::RemoveOnDeath ) |
                             static_cast< uint32_t >( Common::StatusEffectFlag::LockMovement ) |
                             static_cast< uint32_t >( Common::StatusEffectFlag::LockActions ) );
              pTarget->addStatusEffect( grip );
              pEnemy->setFlag( Entity::Immobile );
              m_pharos.grips[ pEnemy->getId() ] = pTarget;
            }
            if( pharos && actionId == 1489 )
              setBroodRage( pEnemy, m_pharos.rage - 4 );
            if( pharos && actionId == 1501 )
            {
              // The helpers telegraph together with Crystalline Shot. One central shower
              // or two flanking showers leave different safe areas around the perimeter.
              auto& rng = Common::Service< Common::Random::RNGMgr >::ref();
              const bool pair = rng.getRandGenerator< int >( 0, 3 ).next() != 0;
              for( unsigned i = 0; i < ( pair ? 2u : 1u ); ++i )
                if( auto helper = getBNpc( 70001728 + i ) )
                {
                  auto center = m_position;
                  if( pair )
                    center.x += i ? 7.f : -7.f;
                  helper->warpTo( center );
                  actionMgr.handleTargetedAction( *helper, 1542, helper->getId(), 0, 110 );
                }
            }
            if( pharos && actionId == 1493 )
            {
              pEnemy->setFlag( Entity::AutoAttackDisabled | Entity::Immobile );
              // The generic Hover status locks actions. Zu must still cast Storm and Alight.
              auto hover = StatusEffect::make_StatusEffect( 412, pEnemy, pEnemy, 0, 3000 );
              hover->setFlag( static_cast< uint32_t >( Common::StatusEffectFlag::BuffCategory ) |
                              static_cast< uint32_t >( Common::StatusEffectFlag::RemoveOnDeath ) );
              pEnemy->addStatusEffect( hover );
              // Anchor the volley to the actual Climb, even when a ground cast delayed it.
              for( size_t i = 0; i < rules->second.size(); ++i )
              {
                auto id = rules->second[ i ].rotation.front();
                if( id == 1494 || id == 1495 )
                  m_actionStates[ ( static_cast< uint64_t >( pEnemy->getId() ) << 32 ) | i ].due =
                    time + ( id == 1494 ? 6800 : 13700 );
              }
            }
            if( pharos && actionId == 1495 )
            {
              pEnemy->removeSingleStatusEffectById( 412 );
              pEnemy->removeFlag( Entity::AutoAttackDisabled | Entity::Immobile );
            }
            if( amdapor && ( actionId == 1082 || actionId == 1047 || actionId == 1074 ) )
              m_amdaporCast = pEnemy->getCurrentAction();
            if( amdapor && actionId == 1047 )
            {
              // Murder Hole resumes six seconds after the three-second Repel cast.
              for( size_t i = 0; i < rules->second.size(); ++i )
                if( rules->second[ i ].rotation.front() == 1044 )
                  m_actionStates[ ( static_cast< uint64_t >( pEnemy->getId() ) << 32 ) | i ].due = time + 9000;
            }

            // Sea of Pitch lands in a cluster of simultaneous four-yalm
            // circles. Snapshot up to three distinct living combatants.
            if( owner && actionId == 1391 && pEnemy->getLayoutId() == 4331588 )
            {
              std::set< uint32_t > marked{ pTarget->getId() };
              while( marked.size() < 3 )
              {
                auto next = randomParticipant( *owner, [&]( const auto& candidate ) {
                  return !marked.count( candidate->getId() ) && inRange( candidate ) && !isCaptive( *candidate );
                } );
                if( !next )
                  break;
                marked.insert( next->getId() );
                actionMgr.handleTargetedAction( *pEnemy, actionId, next->getId(), 0, rule.fallbackPotency );
              }
            }

            // Give each surviving soldier a narrow lead on the ordered target.
            // Tanks can recover enmity and the Colossus keeps its own target.
            if( castrum && actionId == 1151 && pEnemy->getBNpcBaseId() == 1438 && pTarget->isAlive() )
            {
              for( const auto& [ layoutId, pSoldier ] : m_bnpcs )
              {
                if( !pSoldier || !pSoldier->isAlive() || pSoldier->getBNpcBaseId() != 2030 )
                  continue;
                uint32_t highestOther = 0;
                for( const auto& pActor : pSoldier->getHateList() )
                  if( pActor && pActor->getId() != pTarget->getId() )
                    highestOther = std::max( highestOther, pSoldier->hateListGetValue( pActor ) );
                const auto currentHate = pSoldier->hateListGetValue( pTarget );
                if( currentHate <= highestOther )
                {
                  const auto delta = std::min< uint64_t >(
                    static_cast< uint64_t >( highestOther ) + 1 - currentHate,
                    static_cast< uint64_t >( std::numeric_limits< int32_t >::max() ) );
                  pSoldier->hateListUpdate( pTarget, static_cast< int32_t >( delta ) );
                }
                if( pSoldier->getCanSwapTarget() )
                  pSoldier->updateAggroTarget();
              }
            }

            if( cuttersCry && !m_pTeri->getPlayers().empty() )
            {
              if( auto instance = m_pTeri->getAsInstanceContent() )
              {
                auto& player = *m_pTeri->getPlayers().begin()->second;
                if( actionId == 1104 || actionId == 1442 )
                  instance->sendEventLogMessage( player, *instance, actionId == 1104 ? 2097 : 2098 );
                else if( actionId == 1107 )
                  instance->sendEventLogMessage( player, *instance, 2099, { pEnemy->getBNpcNameId() } );
              }
            }
            if( cuttersCry && actionId == 1110 )
              m_pheromones = pEnemy->getCurrentAction();
            if( cuttersCry && actionId == 1107 && spawnParticipant( 4272333, 0, 0, 0, &pEnemy->getPos() ) )
            {
              m_chorusTarget = pTarget;
              m_orbMoveAt = time + 200;
              m_chorusAt = time + 12000;
            }
            if( rule.selfDestruct )
            {
              if( auto cast = pEnemy->getCurrentAction() )
                m_selfDestructs[ pEnemy->getId() ] = cast;
              else if( !pAction->data().CastTime && pEnemy->isAlive() )
                pEnemy->takeDamage( pEnemy->getHp(), false );
            }
            // The handmaidens and final Sentry repeat these spells inside the shared 30s sheet recast.
            const bool manorAdd = haukke && ( ( pEnemy->getBNpcBaseId() == 256 && actionId == 854 ) ||
                                               ( pEnemy->getBNpcBaseId() == 258 && actionId == 1008 ) );
            // Mortal Ray repeats every 17-20 seconds in the middle of Teratotaur's fight.
            const bool mortalRay = qarn && pEnemy->getBNpcBaseId() == 1753 && actionId == 934;
            // Chudo-Yudo chains Rake and Lion's Breath every 4.8s despite the 6s sheet recast.
            const bool chudo = stoneVigil && pEnemy->getLayoutId() == 4000969 && ( actionId == 901 || actionId == 902 );
            // The King uses Whetstone twice inside its shared 60s recast.
            const bool whetstone = palace && actionId == 420;
            const uint32_t recastMs = snowcloak || vigilHard || deepcroftHard || hullbreaker || lostCity || halatali || manorAdd || mortalRay || chudo || whetstone ? 0 : pAction->data().RecastTime * 100;
            if( rule.once )
              state.due = UINT64_MAX;
            else if( ( ( lostCity && !m_definition.ambient ) || ( halatali && ( pEnemy->getBNpcBaseId() == 2757 || pEnemy->getBNpcBaseId() == 2761 ) ) ||
                       ( navel && rule.afterWave ) ) && recastMs < rule.cooldownMs )
            {
              // Keep fixed rotations on the pull clock. Do not replay missed cycles.
              state.due += ( 1 + ( time - state.due ) / rule.cooldownMs ) * rule.cooldownMs;
              if( state.due < time + recastMs )
                state.due += rule.cooldownMs;
            }
            else
              state.due = time + std::max( rule.cooldownMs, recastMs );
            state.index = randomChimera ? pickChimera() : ( state.index + 1 ) % rule.rotation.size();
            if( rule.arenaRadius )
            {
              m_pendingRadius = rule.arenaRadius;
              m_landingAt = time + pAction->data().CastTime * 100;
            }
            if( rule.prisonLayout )
            {
              const auto pos = pTarget->getPos();
              auto prison = spawnParticipant( rule.prisonLayout, 0, 0, 0, &pos, 0.f, pHighest );
              restrain( pTarget, prison, rule.captiveStatus );
            }
            break;
          }
        }
      }
    }
    for( const auto& [ caster, opponent, skill ] : moves )
      moveQuestNpc( *caster, *opponent, skill );
  }

  namespace
  {
    constexpr uint32_t bubbles[] = { 4725425, 70002302, 70002303, 70002304 };
    constexpr uint32_t arms[][ 2 ] = { { 4724958, 4738419 }, { 4738425, 4738420 },
                                      { 4738421, 4738423 }, { 4738424, 4738422 } };
    const Common::Vector3 islands[] = { { -326, 2, 38 }, { -358, 2, 57 }, { -377, 2, 25 }, { -345, 2, 7 } };
    // Index in the client's b0485 water jets, by source and destination island.
    constexpr int jets[][ 4 ] = { { -1, 6, 7, 8 }, { 5, -1, 3, 4 }, { 1, 2, -1, 0 }, { 9, 10, 11, -1 } };

    unsigned islandAt( const Common::Vector3& pos )
    {
      unsigned nearest = 0;
      for( unsigned i = 1; i < 4; ++i )
        if( Common::Util::distance( pos, islands[ i ] ) < Common::Util::distance( pos, islands[ nearest ] ) )
          nearest = i;
      return nearest;
    }

    std::string treeName( unsigned index )
    {
      return index ? "Wildbananatree_" + std::to_string( index ) : "Wildbananatree";
    }

    void isleNotice( Sapphire::Territory& zone, const std::string& text )
    {
      for( const auto& [ id, player ] : zone.getPlayers() )
        Network::Util::Packet::sendChat( *player, Common::ChatType::SystemMessage, text );
    }

    void isleStack( uint16_t id, const Entity::CharaPtr& source, const Entity::CharaPtr& target,
                    unsigned duration, Common::ParamModifier modifier, int perStack )
    {
      auto old = target->getStatusEffectById( id );
      const auto count = old ? std::min( 8, old->getParam() + 1 ) : 1;
      if( old )
        target->removeSingleStatusEffectById( id );
      auto effect = StatusEffect::make_StatusEffect( id, source, target, duration, 3000 );
      // These stacks modify damage or HP only. The sheet's action lock on
      // Damage Up would otherwise silence Sasquatch for a full minute.
      effect->setFlag( static_cast< uint32_t >( id == 443 ? Common::StatusEffectFlag::BuffCategory :
                                                           Common::StatusEffectFlag::DebuffCategory ) |
                       static_cast< uint32_t >( Common::StatusEffectFlag::RemoveOnDeath ) );
      effect->setParam( count );
      effect->setModifier( modifier, count * perStack );
      if( id == 375 )
        effect->setModifier( Common::ParamModifier::HPPercent, -5 * count );
      target->addStatusEffect( effect );
    }

    void isleBind( unsigned id, const Entity::CharaPtr& source, const Entity::CharaPtr& player, unsigned duration )
    {
      auto bind = StatusEffect::make_StatusEffect( id, source, player, duration, 3000 );
      bind->setFlag( bind->getFlag() | static_cast< uint32_t >( Common::StatusEffectFlag::LockMovement ) |
                     static_cast< uint32_t >( Common::StatusEffectFlag::LockActions ) );
      player->addStatusEffect( bind );
    }
  }

  void Encounter::resetHullbreaker()
  {
    if( m_definition.key == "Sasquatch" )
      for( unsigned i = 0; i < 6; ++i )
        if( auto tree = m_pTeri->getAsInstanceContent()->getEObjByName( treeName( i ) ) )
          tree->setHidden( false );
    std::set< Entity::GameObjectPtr > players;
    for( const auto& [ id, player ] : m_pTeri->getPlayers() )
    {
      players.insert( player );
      OfflineParty::addActionTargets( *player, players, false, false );
    }
    for( const auto& actor : players )
      if( auto player = actor->getAsPlayer() )
        for( auto id : { 486, 504, 375, 202, 484, 531 } )
          player->removeSingleStatusEffectById( id );
    m_isle = {};
  }

  bool Encounter::dropBanana( const std::string& name, Entity::Player& player )
  {
    auto& state = m_isle;
    if( !state.thumpAt || state.feedAt || !player.isAlive() || player.getTerritoryId() != m_pTeri->getGuId() )
      return false;
    for( unsigned i = 0; i < 6; ++i )
    {
      if( name != treeName( i ) || ( state.trees & ( 1u << i ) ) )
        continue;
      auto tree = m_pTeri->getAsInstanceContent()->getEObjByName( name );
      if( !tree || tree->getPermissionInvisibility() || Common::Util::distance( tree->getPos(), player.getPos() ) > 5.f )
        return false;
      tree->setHidden( true );
      state.trees |= 1u << i;
      state.tree.reset();
      for( auto id : { 4719793, 70002301 } )
        if( auto thief = getBNpc( id ); thief && thief->isAlive() )
        {
          isleNotice( *m_pTeri, "A smallfoot sifaka steals the bananas!" );
          return true;
        }
      state.feedAt = Common::Util::getTimeMs() + 1500;
      return true;
    }
    return false;
  }

  void Encounter::updateHullbreaker( uint64_t now )
  {
    if( m_definition.key == "KrakenSArm" )
      return updateKraken( now );
    if( auto worm = getBNpc( 4685199 ); worm && worm->isAlive() )
      return updateSjoorm( *worm, now );
    auto boss = getBNpc( 4685196 );
    if( !boss || !boss->isAlive() )
      return;
    auto& state = m_isle;
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    if( !state.hungryAt )
      state.hungryAt = m_startTime + 10000;
    if( !state.thumpAt && now >= state.hungryAt )
    {
      state.thumpAt = now;
      isleNotice( *m_pTeri, "The sasquatch grows hungry! Defeat the smallfoot sifakas, then shake a wild banana tree." );
      for( auto id : { 4719793, 70002301 } )
        spawnParticipant( id, 0, 0, 0, nullptr, 0.f, boss->hateListGetHighest() );
    }
    if( !state.thumpAt )
      return;
    if( state.feedAt && now >= state.feedAt && !boss->hasAction() )
    {
      actions.handleTargetedAction( *boss, 2204, boss->getId(), 0, 0, &encounterSignal );
      isleStack( 443, boss, boss, 60000, Common::ParamModifier::DamageDealtPercent, 10 );
      state.feedAt = state.thumpAt = 0;
      state.hungryAt = now + 46000;
      return;
    }
    if( now >= state.thumpAt && !boss->hasAction() && actions.handleTargetedAction( *boss, 2207, boss->getId(), 0, 70 ) )
    {
      state.thumpAt = now + 6100;
      for( const auto& actor : boss->getActionTargets( false ) )
        if( auto player = actor->getAsPlayer(); player && player->isAlive() && boss->canResolveAction( *player ) &&
            player->getBoundEncounterId() == boss->getBoundEncounterId() && isPositionInside( player->getPos() ) )
          isleStack( 202, boss, player, 16000, Common::ParamModifier::DamageTakenPercent, 10 );
    }
    if( state.tree || state.feedAt )
      return;
    for( auto id : { 4719793, 70002301 } )
      if( auto thief = getBNpc( id ); thief && thief->isAlive() )
        return;
    for( unsigned i = 0; i < 6; ++i )
      if( !( state.trees & ( 1u << i ) ) )
        if( auto tree = m_pTeri->getAsInstanceContent()->getEObjByName( treeName( i ) ); tree &&
            ( !state.tree || Common::Util::distance( tree->getPos(), boss->getPos() ) <
                             Common::Util::distance( state.tree->getPos(), boss->getPos() ) ) )
          state.tree = tree;
  }

  std::optional< Common::Vector3 > Encounter::hullbreakerShelter( unsigned slot ) const
  {
    if( m_status == EncounterStatus::ACTIVE && m_isle.whirlAt && m_isle.submerged && slot < 4 &&
        Common::Util::getTimeMs() + 5800 >= m_isle.whirlAt )
    {
      // Prefer a separate bubble for each party slot. A player can trigger any
      // bubble early, so use the next free one if their original one is gone.
      for( unsigned i = 0; i < 4; ++i )
        if( auto bubble = getBNpc( bubbles[ ( slot + i ) % 4 ] ); bubble && !bubble->hasFlag( Entity::Invisible ) )
          return bubble->getPos();
    }
    return {};
  }

  void Encounter::updateSjoorm( Entity::BNpc& worm, uint64_t now )
  {
    auto& state = m_isle;
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    if( !state.diveAt )
    {
      state.diveAt = m_startTime + 10500;
      state.spittleAt = m_startTime + 28600;
      state.bubbleAt = m_startTime + 30000;
    }
    auto target = worm.hateListGetHighest();
    if( !target )
      return;
    if( state.spittleAt && now >= state.spittleAt && !state.submerged && !worm.hasAction() )
    {
      if( !state.spit )
        actions.handleTargetedAction( worm, 2229, worm.getId(), 0, 0, &encounterSignal );
      auto victim = randomParticipant( worm, [&]( const auto& p ) { return isPositionInside( p->getPos() ); } );
      if( auto helper = worm.getSubActor( "Spittle" + std::to_string( state.spit ) ); helper && victim )
      {
        helper->pos = worm.getPos();
        actions.handleSubActorAction( worm, *helper, 2230, victim->getId(), victim->getPos(), 130 );
      }
      if( ++state.spit == 4 )
      {
        state.spit = 0;
        state.spittleAt += 78500;
      }
      else
        state.spittleAt += 500;
    }
    if( now >= state.bubbleAt )
    {
      for( unsigned i = 0; i < 4; ++i )
      {
        const auto pos = getPos() + Common::Vector3{ i & 1 ? 7.f : -7.f, 0.f, i & 2 ? 7.f : -7.f };
        if( auto bubble = spawnParticipant( bubbles[ i ], 0, 0, 0, &pos ) )
          bubble->removeFlag( Entity::Invisible );
      }
      state.bubbleAt += 80000;
    }
    if( now >= state.diveAt && !state.submerged && !worm.hasAction() )
    {
      state.submerged = true;
      state.breach = target->getPos();
      worm.setFlag( Entity::Untargetable | Entity::Immobile | Entity::AutoAttackDisabled | Entity::Invisible );
      worm.setInvincibilityType( Common::InvincibilityIgnoreDamage );
      if( ++state.dives % 2 == 1 )
      {
        state.rippleAt = now;
        state.ripple = 0;
        state.breachAt = now + 5300;
      }
      else
      {
        state.whirlAt = now + 8500;
        state.breachAt = state.whirlAt + 3200;
        isleNotice( *m_pTeri, "Sjoorm is drawing the water inward! Take shelter in a bubble." );
      }
    }
    if( state.rippleAt && now >= state.rippleAt )
    {
      const auto pos = worm.getPos() + ( state.breach - worm.getPos() ) * ( ++state.ripple / 10.f );
      if( auto helper = worm.getSubActor( "Ripple" ) )
      {
        helper->pos = pos;
        actions.handleSubActorAction( worm, *helper, 2234, worm.getId(), pos, 40 );
      }
      state.rippleAt = state.ripple < 10 ? now + 500 : 0;
    }
    for( auto layout : bubbles )
    {
      auto bubble = getBNpc( layout );
      if( !bubble || bubble->hasFlag( Entity::Invisible ) )
        continue;
      for( const auto& actor : worm.getActionTargets( false ) )
      {
        auto player = actor->getAsPlayer();
        if( !player || !player->isAlive() || player->hasStatusEffect( 486 ) ||
            player->getBoundEncounterId() != worm.getBoundEncounterId() ||
            Common::Util::distance( player->getPos(), bubble->getPos() ) > 1.8f )
          continue;
        actions.handleTargetedAction( *bubble, 2231, player->getId(), 0, 0, &encounterSignal );
        actions.handleTargetedAction( *bubble, 2232, player->getId(), 0, 0, &encounterSignal );
        isleBind( 486, bubble, player, 9500 );
        state.trapped[ layout ] = now + 9500;
        bubble->setFlag( Entity::Invisible );
        break;
      }
    }
    if( state.whirlAt && now >= state.whirlAt )
    {
      if( auto helper = worm.getSubActor( "Whirlpool" ) )
      {
        helper->pos = getPos();
        actions.handleSubActorAction( worm, *helper, 2236, worm.getId(), getPos(), 420 );
      }
      state.whirlAt = 0;
    }
    for( auto it = state.trapped.begin(); it != state.trapped.end(); )
    {
      if( it->second > now )
      {
        ++it;
        continue;
      }
      if( auto bubble = getBNpc( it->first ) )
        actions.handleTargetedAction( *bubble, 2233, bubble->getId(), 0, 28 );
      it = state.trapped.erase( it );
    }
    if( state.breachAt && now >= state.breachAt )
    {
      worm.setPos( state.breach );
      worm.removeFlag( Entity::Untargetable | Entity::Immobile | Entity::AutoAttackDisabled | Entity::Invisible );
      worm.setInvincibilityType( Common::InvincibilityNone );
      actions.handleTargetedAction( worm, 2235, worm.getId(), 0, 170 );
      state.submerged = false;
      state.breachAt = state.rippleAt = 0;
      if( state.dives % 2 == 0 )
        for( auto layout : bubbles )
          if( auto bubble = getBNpc( layout ) )
            bubble->setFlag( Entity::Invisible );
      state.diveAt += state.dives % 2 ? 28800 : 51200;
    }
  }

  std::optional< Common::Vector3 > Encounter::krakenCrossing( const Common::Vector3& from, const Common::Vector3& to ) const
  {
    if( m_definition.key != "KrakenSArm" || m_status != EncounterStatus::ACTIVE )
      return {};
    auto jet = jets[ islandAt( from ) ][ islandAt( to ) ];
    if( jet >= 0 )
      if( auto obj = m_pTeri->getAsInstanceContent()->getEObjByName(
          jet ? "sgvf_w_btl_b0485_" + std::to_string( jet ) : "sgvf_w_btl_b0485" ) )
        return obj->getPos();
    return {};
  }

  std::optional< Common::Vector3 > Encounter::waterspoutHazard() const
  {
    if( m_isle.placed )
      return m_isle.storm;
    return {};
  }

  void Encounter::updateKraken( uint64_t now )
  {
    auto& state = m_isle;
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    auto body = getBNpc( 4724952 );
    if( !body )
      return;
    if( !state.stormAt )
    {
      state.stormAt = m_startTime + 52000;
      state.inkAt = m_startTime + 56000;
      state.tentacleAt = m_startTime + 73000;
      isleNotice( *m_pTeri, "Use the waterspouts to reach the other islands. Defeat eight arms and two tentacles!" );
    }
    Entity::PlayerPtr leader;
    for( const auto& [ id, player ] : m_pTeri->getPlayers() )
    {
      if( !player->isAlive() || !isPositionInside( player->getPos() ) || OfflineParty::isCompanion( player->getId() ) )
        continue;
      if( !leader )
        leader = player;
      if( now < state.crossing[ id ] || player->hasStatusEffect( 504 ) )
        continue;
      for( const auto& island : islands )
      {
        auto jet = krakenCrossing( player->getPos(), island );
        if( !jet || Common::Util::distance( player->getPos(), *jet ) > 1.65f )
          continue;
        player->setPos( island, false, true );
        OfflineParty::rideLift( *player, island );
        state.crossing[ id ] = now + 1500;
        isleStack( 375, body, player, 15000, Common::ParamModifier::DamageTakenPercent, 5 );
        break;
      }
    }
    // A replacement arm belongs to its own island. Other islands need not be cleared first.
    unsigned defeated = 0;
    for( const auto& pair : arms )
    {
      auto first = getBNpc( pair[ 0 ] );
      if( !first || first->isAlive() )
        continue;
      ++defeated;
      auto second = getBNpc( pair[ 1 ] );
      if( second && second->hasFlag( Entity::Invisible ) )
      {
        second->removeFlag( Entity::Invisible | Entity::Untargetable | Entity::Invincible );
        second->setInvincibilityType( Common::InvincibilityNone );
        engageAdd( *second, leader );
      }
      else if( second && !second->isAlive() )
        ++defeated;
    }
    if( !leader )
      return;
    auto island = islandAt( leader->getPos() );
    // A thrown companion cannot path back over open water. Let it return
    // through a spout after landing, unless the owner already followed it.
    std::set< Entity::GameObjectPtr > companions;
    OfflineParty::addActionTargets( *leader, companions, false, false );
    for( const auto& actor : companions )
    {
      if( !OfflineParty::isCompanion( actor->getId() ) )
        continue;
      auto member = actor->getAsPlayer();
      auto jump = state.crossing.find( actor->getId() );
      if( !member || jump == state.crossing.end() || now < jump->second )
        continue;
      state.crossing.erase( jump );
      if( krakenCrossing( member->getPos(), leader->getPos() ) )
      {
        OfflineParty::displace( *member, islands[ island ] );
        isleStack( 375, body, member, 15000, Common::ParamModifier::DamageTakenPercent, 5 );
      }
    }
    auto tentacle = state.tentacles ? getBNpc( 4738425 + state.tentacles ) : nullptr;
    if( !tentacle || !tentacle->isAlive() )
    {
      if( auto victim = state.seized.lock(); state.hurlAt && victim )
        victim->removeSingleStatusEffectById( 504 );
      state.hurlAt = 0;
      state.seized.reset();
    }
    if( ( !tentacle || !tentacle->isAlive() ) && state.tentacles < 2 &&
        ( ( defeated >= 4 && now >= state.tentacleAt ) || defeated == 8 ) )
    {
      const auto pos = islands[ island ] + Common::Vector3{ 5.f, 0.f, 0.f };
      tentacle = getBNpc( 4738426 + state.tentacles );
      if( tentacle )
      {
        tentacle->setPos( pos );
        tentacle->removeFlag( Entity::Invisible | Entity::Untargetable | Entity::Invincible );
        tentacle->setInvincibilityType( Common::InvincibilityNone );
        engageAdd( *tentacle, leader );
        ++state.tentacles;
        state.tentacleAt = now + 40000;
      }
    }
    if( tentacle && tentacle->isAlive() )
    {
      auto tank = tentacle->hateListGetHighest();
      auto follow = tank && tank->isAlive() ? islandAt( tank->getPos() ) : island;
      if( islandAt( tentacle->getPos() ) != follow && !tentacle->hasAction() && !state.hurlAt )
        tentacle->setPos( islands[ follow ] + Common::Vector3{ 5.f, 0.f, 0.f } );
      if( state.hurlAt && now >= state.hurlAt && !tentacle->hasAction() )
      {
        auto victim = state.seized.lock();
        if( victim && victim->isAlive() && victim->getTerritoryId() == m_pTeri->getGuId() )
        {
          victim->removeSingleStatusEffectById( 504 );
          if( actions.handleTargetedAction( *tentacle, 2216, victim->getId(), 0, 125 ) )
          {
            auto landing = islands[ ( islandAt( victim->getPos() ) + 1 ) % 4 ];
            if( OfflineParty::isCompanion( victim->getId() ) )
            {
              OfflineParty::displace( *victim->getAsPlayer(), landing );
              state.crossing[ victim->getId() ] = now + 3500;
            }
            else
            {
              victim->setPos( landing, false, true );
              OfflineParty::rideLift( *victim->getAsPlayer(), landing );
            }
          }
        }
        state.hurlAt = 0;
      }
    }
    if( now >= state.inkAt && !body->hasAction() )
    {
      auto target = leader->getPos();
      for( unsigned i = 0; i < 3; ++i )
        if( auto ink = body->getSubActor( "Ink" + std::to_string( i ) ) )
        {
          ink->pos = body->getPos();
          auto splash = target + Common::Vector3{ ( static_cast< int >( i ) - 1 ) * 4.f, 0.f, i ? 3.f : 0.f };
          actions.handleSubActorAction( *body, *ink, i ? 2213 : 2212, leader->getId(), splash, i ? 55 : 130 );
        }
      if( state.storms > 1 )
        actions.handleTargetedAction( *body, 2318, leader->getId(), 0, 95 );
      state.inkAt += 68000;
    }
    if( now + 9000 >= state.stormAt && !state.placed && state.marked.expired() )
    {
      state.marked = leader;
      isleNotice( *m_pTeri, "A waterspout is following you! Drop it away from the party, then change islands." );
    }
    if( now + 4500 >= state.stormAt && !state.placed )
    {
      auto target = state.marked.lock();
      state.storm = target && target->isAlive() ? target->getPos() : leader->getPos();
      if( auto storm = spawnParticipant( 4770637, 0, 0, 0, &state.storm ) )
      {
        storm->setPos( state.storm );
        storm->removeFlag( Entity::Invisible );
        state.placed = true;
        isleNotice( *m_pTeri, "World's End! Leave the island with the waterspout!" );
      }
    }
    if( now >= state.stormAt )
    {
      if( auto storm = getBNpc( 4770637 ) )
      {
        actions.handleTargetedAction( *storm, 2220, storm->getId(), 0, 360 );
        storm->setFlag( Entity::Invisible );
      }
      state.placed = false;
      state.marked.reset();
      state.stormAt += ++state.storms == 1 ? 64000 : 29000;
    }
  }

  static Entity::EventObjectPtr cityGate( InstanceContent& instance, unsigned index )
  {
    return instance.getEObjByName( "Diabolicalgate_" + std::to_string( index ) );
  }

  bool Encounter::openLostGate( const std::string& name, Entity::Player& player )
  {
    auto& state = m_city;
    if( !getBNpc( 4579347 ) || !player.isAlive() || player.getTerritoryId() != m_pTeri->getGuId() ||
        player.hasStatusEffectByFlag( Common::StatusEffectFlag::LockActions ) || state.gateUntil )
      return false;
    auto instance = m_pTeri->getAsInstanceContent();
    for( unsigned i = 0; i < 8; ++i )
    {
      auto gate = cityGate( *instance, i );
      if( !gate || gate->getName() != name || gate->getPermissionInvisibility() ||
          Common::Util::distance( player.getPos(), gate->getPos() ) > 5.f )
        continue;
      if( !state.opened )
      {
        state.opened = i + 1;
        gate->setHidden( true );
        return true;
      }
      const unsigned first = state.opened - 1;
      state.opened = 0;
      if( ( first ^ 2u ) != i )
      {
        cityGate( *instance, first )->setHidden( false );
        Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage, "The gates do not match." );
        return false;
      }
      gate->setHidden( true );
      state.consumed |= ( 1u << first ) | ( 1u << i );
      state.gateUntil = Common::Util::getTimeMs() + 8000;
      auto boss = getBNpc( 4579347 );
      Action::ActionResultBuilder transit( boss, 1888, 0.f, m_pTeri->getNextActionResultId(), 0 );
      transit.setMainTarget( boss->getId() );
      transit.sendActionResults( { boss } );
      for( const auto& actor : boss->getActionTargets( false ) )
        if( auto member = actor->getAsPlayer(); member && member->isAlive() && isPositionInside( member->getPos() ) &&
            member->getBoundEncounterId() == boss->getBoundEncounterId() )
        {
          auto effect = StatusEffect::make_StatusEffect( 468, boss, member, 8000, 3000 );
          effect->setFlag( effect->getFlag() | static_cast< uint32_t >( Common::StatusEffectFlag::LockMovement ) |
                           static_cast< uint32_t >( Common::StatusEffectFlag::LockActions ) );
          member->addStatusEffect( effect );
        }
      return true;
    }
    return false;
  }

  void Encounter::resetLostCity()
  {
    if( m_city.revealed )
      for( unsigned i = 0; i < 8; ++i )
        if( auto gate = cityGate( *m_pTeri->getAsInstanceContent(), i ) )
          gate->setHidden( true );
    std::set< Entity::GameObjectPtr > players;
    for( const auto& [ id, player ] : m_pTeri->getPlayers() )
    {
      players.insert( player );
      OfflineParty::addActionTargets( *player, players, false, false );
    }
    for( const auto& actor : players )
      if( auto player = actor->getAsPlayer() )
        for( auto id : { 420, 429, 423, 424, 468 } )
          player->removeSingleStatusEffectById( id );
    m_city = {};
  }

  void Encounter::updateLostCity( uint64_t now )
  {
    auto& state = m_city;
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    if( auto boss = getBNpc( 4577658 ); boss && boss->isAlive() )
    {
      if( state.groundCast && boss->getCurrentAction() != state.groundCast )
      {
        if( !state.groundCast->isInterrupted() )
        {
          state.pulseAt = now;
          state.expiresAt = now + 18000;
          if( auto pool = spawnParticipant( 4618278, 0, 0, 0, &state.groundPos ) )
          {
            pool->removeFlag( Entity::Invisible );
            pool->setPos( state.groundPos );
          }
        }
        state.groundCast.reset();
      }
      if( state.pulseAt && now >= state.pulseAt )
      {
        if( now >= state.expiresAt )
        {
          state.pulseAt = 0;
          if( auto pool = getBNpc( 4618278 ) )
            pool->setFlag( Entity::Invisible );
        }
        else
        {
          state.pulseAt = now + 1000;
          for( const auto& actor : boss->getActionTargets( false ) )
            if( auto player = actor->getAsPlayer(); player && player->isAlive() && !isCaptive( *player ) &&
                !player->hasStatusEffect( 19 ) && boss->canResolveAction( *player ) &&
                Common::Util::distance( player->getPos(), state.groundPos ) <= 6.f )
            {
              auto pollen = StatusEffect::make_StatusEffect( 19, boss, player, 4500, 3000 );
              pollen->registerTickEffect( Common::ParamModifier::TickDamage, 30 );
              player->addStatusEffect( pollen );
            }
        }
      }
      if( auto prey = state.prey.lock(); state.devourAt )
      {
        if( !prey || !prey->isAlive() || prey->getTerritoryId() != m_pTeri->getGuId() )
        {
          state.inhaleAt = state.devourAt = 0;
          return;
        }
        if( state.inhaleAt && now >= state.inhaleAt && !boss->hasAction() )
        {
          actions.handleTargetedAction( *boss, 1854, prey->getId(), 0 );
          state.inhaleAt = 0;
        }
        if( now >= state.devourAt && !boss->hasAction() )
        {
          state.devourAt = 0;
          prey->removeSingleStatusEffectById( 420, boss->getId() );
          if( actions.handleTargetedAction( *boss, 1846, prey->getId(), 0, 0, &encounterSignal ) )
          {
            auto maw = spawnParticipant( 70002201, 0, 0, 0, &boss->getPos(), 0.f, boss->hateListGetHighest() );
            if( maw )
            {
              restrain( prey, maw, 421 );
              state.digestAt = now + 3000;
            }
          }
        }
      }
      if( state.digestAt )
      {
        auto prisoner = m_pCaptive.lock();
        auto maw = getBNpc( 70002201 );
        if( !prisoner || !prisoner->isAlive() || !maw || !maw->isAlive() )
        {
          if( maw && maw->isAlive() )
            maw->takeDamage( maw->getHp(), false );
          if( !boss->hasAction() )
          {
            actions.handleTargetedAction( *boss, 1850, boss->getId(), 0, 0, &encounterSignal );
            state.digestAt = 0;
          }
        }
        else if( now >= state.digestAt )
        {
          prisoner->takeDamage( prisoner->getMaxHp() / 8, true, boss->getId() );
          state.digestAt = now + 3000;
        }
      }
      return;
    }

    if( auto wing = getBNpc( 4619009 ) )
    {
      // The first Ranch Wamoura starts the pull. The next ones renew the scent.
      if( !state.wamoura )
        state.wamoura = wing;
      auto beast = getBNpc( 4578116 );
      auto add = state.wamoura;
      if( add->isAlive() )
      {
        if( auto target = add->hateListGetHighest(); target && target->isPlayer() )
          state.prey = target;
      }
      else if( !state.addAt && beast && beast->isAlive() )
      {
        auto target = state.prey.lock();
        if( !target || !target->isAlive() || !isPositionInside( target->getPos() ) )
          target = beast->hateListGetHighest();
        if( !target || !target->isAlive() || target->getTerritoryId() != m_pTeri->getGuId() ||
            !isPositionInside( target->getPos() ) )
          return;
        state.addAt = now + 20000;
        const bool swoop = !state.dustAt || state.airborne;
        state.dustAt = now + 45000;
        state.airborne = false;
        auto previous = state.marked.lock();
        state.stacks = previous == target && target->hasStatusEffect( 429 ) ? std::min( 5u, state.stacks + 1 ) : 1;
        if( previous )
          previous->removeSingleStatusEffectById( 429 );
        state.marked = target;
        auto flakes = StatusEffect::make_StatusEffect( 429, add, target, 45000, 3000 );
        flakes->setParam( state.stacks );
        flakes->setModifier( Common::ParamModifier::DamageTakenPercent, 5 * state.stacks );
        target->addStatusEffect( flakes );
        beast->removeFlag( Entity::Immobile | Entity::AutoAttackDisabled | Entity::Untargetable | Entity::Invisible );
        beast->setInvincibilityType( Common::InvincibilityNone );
        if( swoop )
        {
          beast->setPos( target->getPos() );
          actions.handleTargetedAction( *beast, 1899, beast->getId(), 0, 125 );
        }
      }
      if( !beast || !beast->isAlive() )
        return;
      auto target = state.marked.lock();
      if( target && target->isAlive() && target->hasStatusEffect( 429 ) && now < state.dustAt &&
          target->getTerritoryId() == m_pTeri->getGuId() && isPositionInside( target->getPos() ) )
      {
        if( beast->hateListGetHighest() != target )
          beast->hateListAdd( target, beast->hateListGetHighestValue() - beast->hateListGetValue( target ) + 10000 );
      }
      else if( !state.airborne )
      {
        state.airborne = true;
        state.stacks = 0;
        if( auto current = beast->getCurrentAction() )
          current->interrupt();
        actions.handleTargetedAction( *beast, 1901, beast->getId(), 0, 0, &encounterSignal );
        beast->setFlag( Entity::Immobile | Entity::AutoAttackDisabled | Entity::Untargetable | Entity::Invisible );
        beast->setInvincibilityType( Common::InvincibilityIgnoreDamage );
      }
      if( state.addAt && ( now >= state.addAt || state.airborne ) )
      {
        if( auto next = spawnParticipant( 4635164, 0, 0, 0, nullptr, 0.f, beast->hateListGetHighest() ) )
        {
          state.wamoura = next;
          state.prey.reset();
          state.addAt = 0;
        }
      }
      return;
    }

    auto boss = getBNpc( 4579347 );
    if( !boss || !boss->isAlive() )
      return;
    if( !state.revealed )
    {
      state.revealed = true;
      for( unsigned i = 0; i < 8; ++i )
        if( auto gate = cityGate( *m_pTeri->getAsInstanceContent(), i ) )
          gate->setHidden( false );
      for( const auto& [ id, player ] : m_pTeri->getPlayers() )
        Network::Util::Packet::sendChat( *player, Common::ChatType::SystemMessage,
          "Matching gates: N/E, NE/SE, S/W, SW/NW. Open a pair to escape Ruinous Omen." );
    }
    if( state.cast && boss->getCurrentAction() != state.cast )
    {
      state.omenAt = 0;
      state.cast.reset();
    }
    if( state.gateUntil && now >= state.gateUntil )
      state.gateUntil = 0;
    if( state.groundCast && boss->getCurrentAction() != state.groundCast )
    {
      if( !state.groundCast->isInterrupted() )
      {
        if( auto orb = spawnParticipant( 4617314, 0, 0, 0, &state.groundPos ) )
        {
          orb->setPos( state.groundPos );
          state.pulseAt = now + 6000;
        }
      }
      state.groundCast.reset();
    }
    if( state.pulseAt && now >= state.pulseAt )
    {
      if( auto orb = getBNpc( 4617314 ); orb && orb->isAlive() )
        actions.handleTargetedAction( *orb, 1891, orb->getId(), 0, 120 );
      state.pulseAt = now + 15000;
    }
  }

  void Encounter::releaseStandstill()
  {
    for( const auto& player : m_halatali.bound )
      player->removeSingleStatusEffectById( 434 );
    m_halatali.bound.clear();
    if( m_halatali.device && m_halatali.device->getName().find( "Thalsscepter" ) == 0 )
    {
      m_halatali.device->setHidden( true );
      m_halatali.device.reset();
    }
  }

  void Encounter::updateHalataliHard( uint64_t now )
  {
    auto& state = m_halatali;
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    auto instance = m_pTeri->getAsInstanceContent();
    if( !instance )
      return;

    // Select from the same candidates as a damage snapshot, including virtual players.
    auto players = [ & ]( const Entity::CharaPtr& source ) {
      std::vector< Entity::CharaPtr > result;
      for( const auto& actor : source->getActionTargets( false ) )
        if( auto player = actor->getAsPlayer(); player && player->isAlive() &&
            player->getBoundEncounterId() == source->getBoundEncounterId() &&
            isPositionInside( player->getPos() ) && source->canResolveAction( *player ) )
          result.push_back( player );
      return result;
    };
    if( state.wall && state.wall->getSourceChara()->getCurrentAction() != state.wall )
    {
      auto mammet = state.wall->getSourceChara();
      if( !state.wall->isInterrupted() && mammet->isAlive() && state.cast && state.cast->getId() == 2075 )
        for( const auto& player : players( state.cast->getSourceChara() ) )
          if( Common::Util::distance( player->getPos(), mammet->getPos() ) <= 6.f )
            player->addStatusEffect( StatusEffect::make_StatusEffect( 169, mammet, player, 18000, 3000 ) );
      state.wall.reset();
    }

    if( state.cast && state.cast->getSourceChara()->getCurrentAction() != state.cast )
    {
      auto source = state.cast->getSourceChara();
      const auto id = state.cast->getId();
      const bool landed = source->isAlive() && !state.cast->isInterrupted();
      state.cast.reset();
      state.device.reset();
      if( landed && id == 2099 )
      {
        for( const auto& player : players( source ) )
          if( !player->hasStatusEffect( 476 ) )
          {
            auto stone = StatusEffect::make_StatusEffect( 435, source, player, 6000, 3000 );
            stone->setModifier( Common::ParamModifier::DamageTakenPercent, 20 );
            player->addStatusEffect( stone );
          }
        state.eyeAt = now + 7600;
      }
      if( landed && id == 2127 )
      {
        auto targets = players( source );
        auto rng = Common::Service< Common::Random::RNGMgr >::ref().getRNGEngine();
        std::shuffle( targets.begin(), targets.end(), *rng );
        // Always leave a rescuer in a partial party.
        if( targets.size() > 1 )
        {
          targets.resize( std::min< size_t >( 2, targets.size() - 1 ) );
          const auto index = state.scepter++ % 4;
          state.device = instance->getEObjByName( index ? "Thalsscepter_" + std::to_string( index ) : "Thalsscepter" );
          if( state.device )
          {
            state.device->setHidden( false );
            for( const auto& player : targets )
            {
              auto bind = StatusEffect::make_StatusEffect( 434, source, player, 16500, 3000 );
              bind->setFlag( bind->getFlag() | static_cast< uint32_t >( Common::StatusEffectFlag::LockMovement ) |
                             static_cast< uint32_t >( Common::StatusEffectFlag::LockActions ) );
              player->addStatusEffect( bind );
            }
            state.bound = std::move( targets );
          }
        }
      }
    }

    if( !state.bound.empty() )
    {
      auto mage = getBNpc( 4600224 );
      if( !mage || !mage->isAlive() || std::none_of( state.bound.begin(), state.bound.end(),
          []( const auto& member ) { return member->isAlive() && member->hasStatusEffect( 434 ); } ) )
        releaseStandstill();
    }

    // Bestial Roar repeats only while the exposed eye survives.
    if( auto beast = getBNpc( 4600223 ); beast && beast->isAlive() )
    {
      if( state.eyeAt && now >= state.eyeAt )
      {
        state.eyeAt = 0;
        auto eye = spawnParticipant( 70002101, 0, 0, 0, &beast->getPos(), 0.f, beast->hateListGetHighest() );
        state.roarAt = eye ? now : 0;
        state.roars = 0;
      }
      if( !state.roarAt )
        return;
      auto eye = getBNpc( 70002101 );
      if( !eye || !eye->isAlive() )
      {
        state.roarAt = 0;
        return;
      }
      if( Common::Util::distance( eye->getPos(), beast->getPos() ) > 0.5f )
        eye->setPos( beast->getPos() );
      if( now >= state.roarAt && actions.handleTargetedAction( *beast, 2105, beast->getId(), 0, 85 ) )
      {
        state.roarAt = now + 8050;
        state.roars = std::min( 5u, state.roars + 1 );
        for( const auto& player : players( beast ) )
        {
          auto vuln = StatusEffect::make_StatusEffect( 202, beast, player, 15000, 3000 );
          vuln->setParam( state.roars );
          vuln->setModifier( Common::ParamModifier::DamageTakenPercent, 10 * state.roars );
          player->addStatusEffect( vuln );
        }
      }
    }
  }

  void Encounter::updateBrayfloxHard( uint64_t now )
  {
    auto crossed = [ & ]( uint64_t at ) { return m_lastTick < at && at <= now; };
    const auto elapsed = now - m_startTime;
    auto due = [ & ]( uint64_t first, uint64_t interval ) {
      return elapsed >= first && crossed( now - ( elapsed - first ) % interval );
    };
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    if( auto boss = getBNpc( 4598120 ); boss && boss->isAlive() )
    {
      auto target = boss->hateListGetHighest();
      if( !target )
        return;
      if( due( 10000, 30000 ) )
        spawnParticipant( ( elapsed - 10000 ) / 30000 % 2 ? 4621489 : 4598123, 0, 0, 0, nullptr, 0.f, target );

      // Two Hot Cross Bombs each emit perpendicular lines, 0.6s apart.
      for( int pair = 0; pair < 2; ++pair )
      {
        if( !due( 11100 + pair * 600, 15000 ) )
          continue;
        auto mark = randomParticipant( *boss, []( const auto& ) { return true; } );
        const auto center = mark ? mark->getPos() : target->getPos();
        for( int axis = 0; axis < 2; ++axis )
          if( auto line = boss->getSubActor( "Cross" + std::to_string( 2 * pair + axis ) ) )
          {
            line->rot = axis ? 1.5707963f : 0.f;
            line->pos = center + ( axis ? Common::Vector3{ -25.f, 0.f, 0.f } : Common::Vector3{ 0.f, 0.f, -25.f } );
            actions.handleSubActorAction( *boss, *line, 1923, boss->getId(), line->pos, 125 );
          }
      }
      return;
    }
    if( auto boss = getBNpc( 4598126 ); boss && boss->isAlive() )
    {
      auto target = boss->hateListGetHighest();
      if( !target )
        return;
      if( due( 7700, 28000 ) )
        spawnParticipant( ( elapsed - 7700 ) / 28000 % 2 ? 4621513 : 4621512, 0, 0, 0, nullptr, 0.f, target );
      // The soldier on the ledge throws barrels onto party members. Remember
      // their landing positions for the next Ceruleum Explosion.
      if( due( 8000, 5000 ) )
      {
        auto soldier = spawnParticipant( 4621514, 0, 0, 0, nullptr, 0.f, target );
        auto mark = randomParticipant( *boss, []( const auto& ) { return true; } );
        if( soldier && mark && actions.handleTargetedAction( *soldier, 1926, mark->getId(), 0, 40 ) )
        {
          if( m_bray.pools.size() == 6 )
            m_bray.pools.erase( m_bray.pools.begin() );
          m_bray.pools.push_back( mark->getPos() );
        }
      }
      if( m_bray.surge && !boss->getCurrentAction() )
      {
        if( !m_bray.surge->isInterrupted() )
        {
          for( size_t i = 0; i < m_bray.pools.size(); ++i )
            if( auto pool = boss->getSubActor( "Pool" + std::to_string( i ) ) )
            {
              pool->pos = m_bray.pools[ i ];
              actions.handleSubActorAction( *boss, *pool, 1927, boss->getId(), pool->pos, 100 );
            }
        }
        m_bray.pools.clear();
        m_bray.surge.reset();
      }
      return;
    }

    auto boss = getBNpc( 4599073 );
    if( !boss || !boss->isAlive() )
      return;
    auto target = boss->hateListGetHighest();
    if( !target )
      return;
    if( !m_bray.start )
    {
      static constexpr unsigned hp[] = { 80, 50, 20 };
      if( m_bray.phase >= 3 || boss->getHpPercent() > hp[ m_bray.phase ] ||
          now < m_bray.resume || boss->getCurrentAction() )
        return;
      if( !actions.handleTargetedAction( *boss, 1928, boss->getId(), 0, 0, &encounterSignal ) )
        return;
      m_bray.start = now;
      ++m_bray.phase;
      boss->setInvincibilityType( Common::InvincibilityStayAlive );
    }
    auto at = [ & ]( uint64_t offset ) { return crossed( m_bray.start + offset ); };
    const auto center = getArenaCenter();
    if( at( 2400 ) )
    {
      boss->setInvincibilityType( Common::InvincibilityIgnoreDamage );
      boss->setFlag( Entity::Immobile | Entity::AutoAttackDisabled );
      boss->addStatusEffect( StatusEffect::make_StatusEffect( 481, boss, boss, 75000, 3000 ) );
    }
    // Hit and Run is recorded only on contact. Approximate a lap every
    // ten seconds and sample nearby combatants as the machine passes.
    const auto phaseTime = now - m_bray.start;
    if( phaseTime >= 2400 && boss->hasStatusEffect( 481 ) )
    {
      const auto angle = static_cast< float >( phaseTime % 10000 ) * 0.00062831853f;
      auto pos = center + Common::Vector3{ 15.f * std::sin( angle ), 0.f, 15.f * std::cos( angle ) };
      if( auto nav = m_pTeri->getNaviProvider() )
      {
        const auto floor = nav->findNearestPosition( pos.x, pos.y, pos.z );
        if( Common::Util::distance( floor, pos ) <= 3.f )
          pos = floor;
      }
      boss->setPos( pos, false );
      boss->setRot( angle + 1.57079633f );
      boss->sendPositionUpdate( now );
      if( crossed( now - phaseTime % 1000 ) )
        for( const auto& player : boss->getHateList() )
          if( player && player->isPlayer() && player->isAlive() &&
              Common::Util::distance( pos, player->getPos() ) < 4.f )
            actions.handleTargetedAction( *boss, 1942, player->getId(), 0, 235 );
    }
    if( at( 6200 ) )
      spawnParticipant( 4621581, 0, 0, 0, nullptr, 0.f, target );
    if( at( 21600 ) )
      actions.handleTargetedAction( *boss, 1933, boss->getId(), 0, 0, &encounterSignal );

    // Each observed carpet has eighteen independent bomb actors. The ring
    // positions approximate the spread. Player hits can push them apart.
    if( at( 26500 ) )
    {
      TimepointDataBNpcSpawner wave{};
      wave.m_layoutId = 4621582;
      wave.m_count = wave.m_maxCount = 18;
      for( int i = 0; i < 18; ++i )
      {
        const float radius = i < 6 ? 5.f : 13.f;
        const float angle = i * ( i < 6 ? 1.04719755f : 0.52359878f );
        wave.m_positions.push_back( { center.x + radius * std::sin( angle ), center.y, center.z + radius * std::cos( angle ) } );
      }
      spawnWave( boss, wave, &m_bray.bombs );
    }
    for( size_t i = 0; i < m_bray.bombs.size(); ++i )
    {
      auto& bomb = m_bray.bombs[ i ];
      if( bomb && bomb->isAlive() && at( 39200 + 600 * ( i / 6 ) ) )
        actions.handleTargetedAction( *bomb, 1935, bomb->getId(), 0, 95 );
    }
    if( at( 43600 ) )
    {
      for( auto& bomb : m_bray.bombs )
      {
        bomb->hateListClear();
        m_pTeri->removeActor( bomb );
      }
      m_bray.bombs.clear();
    }
    if( m_bray.phase == 3 && at( 44500 ) )
    {
      actions.handleTargetedAction( *boss, 1934, boss->getId(), 0, 0, &encounterSignal );
      spawnParticipant( 4621583, 0, 0, 0, &center, 0.f, target );
    }
    if( m_bray.phase == 3 && at( 69000 ) )
      if( auto giant = getBNpc( 4621583 ); giant && giant->isAlive() )
        actions.handleTargetedAction( *giant, 1936, giant->getId(), 0, 1500 );
    if( at( m_bray.phase == 3 ? 73000 : 43800 ) )
    {
      if( auto giant = getBNpc( 4621583 ); giant && giant->isAlive() )
      {
        giant->hateListClear();
        removeBNpc( 4621583 );
        m_pTeri->removeActor( giant );
      }
      boss->warpTo( center );
      boss->removeSingleStatusEffectById( 481 );
      boss->removeFlag( Entity::Immobile | Entity::AutoAttackDisabled );
      boss->setInvincibilityType( Common::InvincibilityNone );
      m_bray.start = 0;
      m_bray.resume = now + 5000;
    }
  }

  void Encounter::updateAsh( uint64_t time )
  {
    auto ash = getBNpc( 4505862 );
    if( !ash || !ash->isAlive() )
      return;
    auto target = ash->hateListGetHighest();
    if( !target )
      return;

    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    // The room is centered at the origin. Ash starts west of center.
    const Common::Vector3 center{};
    auto crossed = [ & ]( uint64_t at ) { return m_lastTick < at && time >= at; };
    // Prime Guillotine calls four staggered Dismember lines, each with a
    // four-second warning. Keep their slots independent of the charge lanes.
    if( m_ash.guillotineCast && !m_ash.guillotineCast->isInterrupted() )
      for( int i = 0; i < 4; ++i )
        if( crossed( m_ash.guillotine + 3700 + 500 * i ) )
          if( auto blade = ash->getSubActor( "Blade" + std::to_string( i ) ) )
          {
            blade->pos = center + Common::Vector3{ ( i - 1.5f ) * 8.f, 0.f, -17.f };
            blade->rot = 0.f;
            actions.handleSubActorAction( *ash, *blade, 1708, ash->getId(), blade->pos, 165 );
          }
    const auto now = time - m_startTime;
    // Sample the Scythe route once per 2.6s pulse.
    if( now >= 24200 && crossed( time - ( now - 24200 ) % 2600 ) )
      if( auto blade = ash->getSubActor( "Scythe" ) )
      {
        const auto route = m_pTeri->getServerPathPoints( 85019001 );
        if( !route.empty() )
        {
          blade->pos = route[ ( now - 24200 ) / 2600 % route.size() ];
          actions.handleSubActorAction( *ash, *blade, 1707, ash->getId(), blade->pos, 95 );
        }
      }
    if( !m_ash.chargeCast || m_ash.chargeCast->isInterrupted() )
      return;
    if( crossed( m_ash.charge + 1000 ) )
    {
      spawnParticipant( 4505866, 0, 0, 0, nullptr, 0.f, target );
      spawnParticipant( 4505872, 0, 0, 0, nullptr, 0.f, target );
    }
    // Seven simultaneous four-yalm lanes leave a safe gap in the formation.
    if( crossed( m_ash.charge + 4200 ) )
    {
      const auto wave = m_ash.volley++;
      const int gap = static_cast< int >( ( 3 + 3 * wave ) % 8 );
      for( int i = 0; i < 7; ++i )
        if( auto lance = ash->getSubActor( "Lance" + std::to_string( i ) ) )
        {
          const float offset = ( i + ( i >= gap ) - 3.5f ) * 4.f;
          lance->pos = center + Common::Vector3{ offset, 0.f, -18.f };
          lance->rot = 0.f;
          actions.handleSubActorAction( *ash, *lance, 1706, ash->getId(), lance->pos, 220 );
        }
    }
  }

  // Timed adds use the pull clock. A wipe resets the schedule and a long tick
  // cannot replay a backlog of explosions.
  static void updateCopperbellHard( Encounter& fight, uint64_t previous, uint64_t now )
  {
    auto due = [ previous, now ]( uint64_t first, uint64_t period = 0 ) {
      if( now < first )
        return false;
      return previous < ( period ? now - ( now - first ) % period : first );
    };
    if( auto mage = fight.getBNpc( 4497410 ); mage && mage->isAlive() )
    {
      auto target = mage->hateListGetHighest();
      auto summon = [ & ]( uint32_t layout ) {
        fight.spawnParticipant( layout, 0, 0, 0, nullptr, 0.f, target );
      };
      if( due( 1500 ) )
        for( auto id : { 4497412u, 4497414u, 4497416u } )
          summon( id );
      if( due( 5000 ) )
        for( auto id : { 4497424u, 4497425u, 4497427u } )
          summon( id );
      if( due( 15500 ) )
        for( auto id : { 4497429u, 4497430u, 4497431u } )
          summon( id );
      if( due( 20500 ) )
        for( auto id : { 4507181u, 4507182u } )
          summon( id );
      if( due( 22500, 20000 ) && now < 65000 )
        summon( 4497437 );
    }
    if( auto golem = fight.getBNpc( 4498668 ); golem && golem->isAlive() )
    {
      auto crew = golem->hateListGetHighest();
      if( !crew || !crew->isAlive() )
        return;
      if( due( 23000, 23500 ) )
        fight.spawnParticipant( 4498671, 0, 0, 0, nullptr, 0.f, crew );
      if( due( 32000, 24000 ) && golem->getHpPercent() > 35 )
        fight.spawnParticipant( 4498669, 0, 0, 0, &crew->getPos(), 0.f, crew );

      // The offline party operates the device. Place the Waymaker on the far
      // side of the golem, then resolve Burst at that spot even if it moves.
      if( due( 16000, 22000 ) )
      {
        auto pos = golem->getPos();
        const auto party = golem->getHateList();
        float best = -1.f;
        for( unsigned i = 0; i < 12; ++i )
        {
          const float angle = i * 0.52359878f;
          auto spot = golem->getPos();
          spot.x += 4.f * std::cos( angle );
          spot.z += 4.f * std::sin( angle );
          float nearest = 7.f;
          for( const auto& player : party )
            if( player && player->isPlayer() && player->isAlive() )
              nearest = std::min( nearest, Common::Util::distance( player->getPos(), spot ) );
          if( nearest > best )
          {
            best = nearest;
            pos = spot;
          }
        }
        fight.spawnParticipant( 4498690, 0, 0, 0, &pos );
      }
      if( due( 21000, 22000 ) )
      {
        auto bomb = fight.getBNpc( 4498690 );
        if( !bomb || !bomb->isAlive() )
          return;
        Action::ActionResultBuilder burst( crew, 1691, 0.f, fight.getTeriPtr()->getNextActionResultId(), 0 );
        burst.setCastActorId( bomb->getId() );
        burst.setCastPosition( bomb->getPos(), bomb->getRotUInt16() );
        burst.setMainTarget( golem->getId() );
        std::vector< Entity::CharaPtr > hits;
        auto hit = [ & ]( Entity::CharaPtr target, uint32_t amount ) {
          if( target && target->isAlive() && Common::Util::distance( bomb->getPos(), target->getPos() ) <= 6.f )
          {
            burst.fixedDamage( target, amount );
            hits.push_back( target );
          }
        };
        hit( golem, 30000 );
        for( auto& player : golem->getHateList() )
          if( player && player->isPlayer() )
            hit( player, 2000 );
        burst.sendActionResults( hits );
        bomb->takeDamage( bomb->getHp(), false );
      }
    }
    if( auto biggy = fight.getBNpc( 4507199 ); biggy && biggy->isAlive() && !fight.getBNpc( 4498670 ) )
      fight.spawnParticipant( 4498670, 0, 0, 0, &biggy->getPos(), 0.f, biggy->hateListGetHighest() );

    auto giant = fight.getBNpc( 4507086 );
    if( !giant || !giant->isAlive() || now < 16000 )
      return;
    auto target = giant->hateListGetHighest();
    if( giant->getHpPercent() <= 65 && due( 16000, 30000 ) )
      fight.spawnParticipant( 4577644, 0, 0, 0, nullptr, 0.f, target );

    // Two alternating worms trace the sand in 600 ms steps. The cast's
    // position is locked to the moving source, not a homing player target.
    const auto step = ( now - 16000 ) / 600;
    auto& actions = Common::Service< Manager::ActionMgr >::ref();
    if( due( 16000, 600 ) )
    {
      const auto layout = step % 2 ? 4549506u : 4508145u;
      const auto route = fight.getTeriPtr()->getServerPathPoints( step % 2 ? 85018002 : 85018001 );
      if( !route.empty() )
      {
        auto pos = route[ ( step / 2 ) % route.size() ];
        auto worm = fight.getBNpc( layout );
        if( !worm )
          worm = fight.spawnParticipant( layout, 0, 0, 0, &pos );
        if( worm )
        {
          worm->warpTo( pos );
          actions.handleTargetedAction( *worm, 1689, worm->getId(), 0, 60 );
        }
      }
    }
    if( due( 34000, 30000 ) && target )
    {
      auto worm = fight.spawnParticipant( 4508154, 0, 0, 0, &target->getPos() );
      if( worm )
      {
        worm->warpTo( target->getPos() );
        actions.handleTargetedAction( *worm, 1835, worm->getId(), 0, 85 );
      }
    }
    if( due( 70000, 55000 ) )
      if( auto worm = fight.getBNpc( 4508145 ) )
        actions.handleTargetedAction( *worm, 1838, worm->getId(), 0, 115 );
  }

  void Encounter::start()
  {
    setStatus( EncounterStatus::ACTIVE );
  }

  // The field reports give the whirlwinds a separate caster (base 570).
  // Snapshot a player's position for each circle, keeping the boss's own cast slot free.
  static void updateCharybdis( Entity::BNpc& boss, const EncounterAction& rule,
                               EncounterActionState& state, uint64_t now )
  {
    if( !boss.isAlive() || boss.getState() != Entity::BNpcState::Combat || !boss.hateListGetHighest() )
    {
      state = {};
      return;
    }
    if( boss.getFateId() == 506 && boss.getHpPercent() <= 1 )
      return;
    if( !state.due )
      state.due = now + rule.initialDelayMs.value_or( 0 );
    if( now < state.due )
      return;

    auto target = randomParticipant( boss, [ & ]( const auto& player ) {
      return player->getFateId() == boss.getFateId() &&
             Common::Util::distance( boss.getPos(), player->getPos() ) <= rule.range;
    } );
    if( !target )
      return;

    for( size_t i = 0; i < boss.getSubActorCount(); ++i )
    {
      auto circle = boss.getSubActor( "Charybdis" + std::to_string( i ) );
      if( !circle || !circle->actorId || circle->pAction )
        continue;
      circle->pos = target->getPos();
      auto& actions = Common::Service< Manager::ActionMgr >::ref();
      if( !actions.handleSubActorAction( boss, *circle, 772, 0, circle->pos, rule.fallbackPotency ) )
        return;
      if( boss.getFateId() == 505 )
        state.due = now + rule.cooldownMs;
      else
      {
        // Phase two opens with a single circle, then bursts of three, four and five.
        // Leave the final pattern repeating on long pulls.
        static constexpr uint32_t gaps[] = { 10000, 1000, 1000, 43000, 1000, 500, 500, 12000,
                                             1000, 1000, 1000, 1000, 0 };
        state.due = now + ( !gaps[ state.index ] ? rule.cooldownMs : gaps[ state.index ] );
        if( ++state.index == std::size( gaps ) )
          state.index = 8;
      }
      break;
    }
  }

  void Encounter::update( uint64_t currTime )
  {
    auto elapsed = currTime - m_startTime;
    auto dt = currTime - m_lastTick;
    auto dtRange = currTime - m_lastRangeTick;

    // Keep flying attendants at their authored offset, including height.
    // A ground path would pull them down to the navmesh during the escape.
    if( !m_definition.retreatPhase.empty() && m_bossBnpcs.size() == 1 )
    {
      const auto& boss = m_bossBnpcs.begin()->second;
      for( const auto& actor : m_definition.participants )
      {
        if( !actor.followsBoss )
          continue;
        if( auto follower = getBNpc( actor.layoutId ) )
        {
          const auto pos = boss->getPos() + ( follower->getSpawnPos() - boss->getSpawnPos() );
          if( Common::Util::distance( pos, follower->getPos() ) > 0.05f )
          {
            follower->setRot( boss->getRot() );
            follower->setPos( pos );
          }
        }
      }
    }

    if( m_status == EncounterStatus::UNINITIALIZED || m_status == EncounterStatus::SUCCESS )
    {
      // The retreat phase includes dialogue after the arena has unsealed.
      if( m_retreatEnd )
        m_pTimeline->update( currTime );
      if( m_retreatEnd && currTime >= m_retreatEnd )
      {
        // A successful encounter releases its arena immediately. A fleeing
        // boss still needs time to finish the route, especially after a slow
        // start. Bound the wait in case a waypoint is unreachable.
        if( currTime - m_retreatEnd < 60000 )
          for( const auto& [ id, boss ] : m_bossBnpcs )
            if( auto controller = boss->getController(); controller && boss->isAlive() && controller->getPath().m_active )
              return;
        removeBNpcs( true );
        m_retreatEnd = 0;
      }
      return;
    }

    // Resolve Self-destruct before advancing waves. Otherwise a final bomb
    // can leave the encounter with no enmity and trigger a false wipe.
    for( auto it = m_selfDestructs.begin(); it != m_selfDestructs.end(); )
    {
      auto cast = it->second;
      auto source = cast->getSourceChara();
      if( source && source->isAlive() && source->getCurrentAction() == cast )
      {
        ++it;
        continue;
      }
      it = m_selfDestructs.erase( it );
      if( source && cast->getId() == 1545 && m_pTeri->getTerritoryTypeId() == 160 )
      {
        if( auto zu = getBNpc( 4378134 ); zu && zu->isAlive() )
        {
          if( source->isAlive() && !cast->isInterrupted() )
          {
            const auto egg = source->getAsBNpc()->getLayoutId();
            // Each extra chick layout follows its egg by four slots in s1d4.
            const auto chick = egg == 4391499 ? 4391497u : egg == 4391501 ? 4391498u : egg + 4;
            auto target = zu->hateListGetHighest();
            if( source->getAsBNpc()->getBNpcBaseId() == 2295 )
              if( auto chosen = randomParticipant( *zu, []( const auto& ) { return true; } ) )
                target = chosen;
            spawnParticipant( chick, 0, 0, 0, &source->getPos(), 0.f, target );
          }
          else if( !source->isAlive() )
          {
            // The broken egg signals Brood Rage to Zu without interrupting her current cast.
            Action::ActionResultBuilder rage( source, 1544, 0.f, m_pTeri->getNextActionResultId(), 0 );
            rage.setMainTarget( zu->getId() );
            rage.sendActionResults( { zu } );
            const bool wasEnraged = m_pharos.rage >= 16;
            setBroodRage( zu, m_pharos.rage + 8 );
            m_pharos.decayAt = currTime + 5000;
            if( !wasEnraged && m_pharos.rage >= 16 )
            {
              const auto& rules = m_definition.actions.at( zu->getBNpcNameId() );
              for( size_t i = 0; i < rules.size(); ++i )
                if( rules[ i ].rotation.front() == 1489 )
                  m_actionStates[ ( static_cast< uint64_t >( zu->getId() ) << 32 ) | i ].due = currTime + 3500;
            }
          }
        }
      }
      if( source && source->isAlive() && !cast->isInterrupted() )
      {
        if( cast->getId() == 949 && m_pTeri->getTerritoryTypeId() == 159 )
        {
          source->setInvincibilityType( Common::InvincibilityNone );
          if( auto king = getBNpc( 4084028 ); king && king->isAlive() )
          {
            if( auto stacks = king->getStatusEffectById( 351 ) )
            {
              stacks->setParam( stacks->getParam() + 1 );
              king->sendStatusEffectUpdate();
            }
            else
            {
              auto rancor = StatusEffect::make_StatusEffect( 351, king, king, 0, 3000 );
              rancor->setFlag( static_cast< uint32_t >( Common::StatusEffectFlag::BuffCategory ) |
                               static_cast< uint32_t >( Common::StatusEffectFlag::RemoveOnDeath ) );
              rancor->setParam( 1 );
              king->addStatusEffect( rancor );
            }
          }
        }
        // Granite Sepulchre has no area of effect. Only the prisoner is hit
        // when the gaol finishes casting before the party can break it.
        if( cast->getId() == 1477 && getBNpc( m_prisonLayout ) == source )
          if( auto prisoner = m_pCaptive.lock(); prisoner && prisoner->isAlive() )
            prisoner->takeDamage( prisoner->getMaxHp() * 3 / 4, true, source->getId() );
        source->takeDamage( source->getHp(), false );
      }
    }

    if( m_definition.ambient || m_definition.fate.id )
    {
      m_pTimeline->update( currTime );
      if( m_definition.fate.id >= 196 && m_definition.fate.id <= 207 )
        updateGungnir( currTime );
      if( m_definition.fate.id == 505 || m_definition.fate.id == 506 )
      {
        auto boss = getBNpc( m_definition.fate.trackHpLayout );
        auto rules = m_definition.actions.find( 655 );
        if( boss && rules != m_definition.actions.end() )
          for( const auto& rule : rules->second )
            if( rule.rotation.front() == 772 && rule.baseId == boss->getBNpcBaseId() )
              updateCharybdis( *boss, rule, m_actionStates[ static_cast< uint64_t >( boss->getId() ) << 32 | UINT32_MAX ], currTime );
      }
      updateActions( currTime );
      return;
    }
    if( m_prisonLayout )
    {
      auto captive = m_pCaptive.lock();
      auto prison = getBNpc( m_prisonLayout );
      if( !captive || !captive->isAlive() || captive->getTerritoryId() != m_pTeri->getGuId() ||
          !prison || !prison->isAlive() )
        releaseCaptive();
    }
    updateBoundary( currTime );
    if( m_pTeri->getTerritoryTypeId() == 167 )
      updateAmdapor();
    if( m_pTeri->getTerritoryTypeId() == 160 )
      updatePharos( currTime );
    if( m_pTeri->getTerritoryTypeId() == 160 && ( m_definition.key == "SymondTheUnsinkable" || m_definition.key == "Siren" ) )
    {
      const bool siren = m_definition.key == "Siren";
      auto boss = getBNpc( siren ? 4378135 : 4378133 );
      auto helper = getBNpc( siren ? 70001730 : 70001728 );
      if( boss && boss->isAlive() && helper && helper->isAlive() )
      {
        auto& actions = Common::Service< World::Manager::ActionMgr >::ref();
        for( const auto& target : boss->getHateList() )
        {
          if( !target || !target->isAlive() || target->getTerritoryId() != m_pTeri->getGuId() )
            continue;
          if( auto effect = target->getStatusEffectById( siren ? 370 : 374 ) )
          {
            if( siren && target->getHp() == target->getMaxHp() )
              target->removeSingleStatusEffectById( 370 );
            else if( siren ? currTime + 250 >= effect->getStartTimeMs() + effect->getDuration() : effect->getParam() >= 3 )
            {
              if( actions.handleTargetedAction( *helper, siren ? 1675 : 1500, target->getId(), 0 ) )
                target->removeSingleStatusEffectById( siren ? 370 : 374 );
            }
          }
        }
      }
    }
    if( m_status == EncounterStatus::ACTIVE && m_pTeri->getTerritoryTypeId() == 350 && currTime >= m_startTime )
      updateAsh( currTime );
    if( m_status == EncounterStatus::ACTIVE && m_pTeri->getTerritoryTypeId() == 360 && !m_definition.ambient && currTime >= m_startTime )
      updateHalataliHard( currTime );
    if( m_status == EncounterStatus::ACTIVE && m_pTeri->getTerritoryTypeId() == 363 && !m_definition.ambient && currTime >= m_startTime )
      updateLostCity( currTime );
    if( m_status == EncounterStatus::ACTIVE && m_pTeri->getTerritoryTypeId() == 367 && currTime >= m_startTime )
    {
      updateQarnHard( currTime );
      if( m_status != EncounterStatus::ACTIVE )
        return;
    }
    if( m_status == EncounterStatus::ACTIVE && m_pTeri->getTerritoryTypeId() == 387 && currTime >= m_startTime &&
        ( m_definition.key == "Karlabos" || m_definition.key == "CaptainMadison" || m_definition.key == "Kraken" ||
          m_definition.key == "DrownedWench" || m_definition.key == "DrownedCourtesans" ) )
    {
      updateSastashaHard( currTime );
      if( m_status != EncounterStatus::ACTIVE )
        return;
    }
    if( m_status == EncounterStatus::ACTIVE && m_pTeri->getTerritoryTypeId() == 371 && currTime >= m_startTime &&
        ( m_definition.key == "Wandil" || m_definition.key == "Yeti" || m_definition.key == "Fenrir" ) )
    {
      updateSnowcloak( currTime );
      if( m_status != EncounterStatus::ACTIVE )
        return;
    }
    if( m_status == EncounterStatus::ACTIVE && m_pTeri->getTerritoryTypeId() == 365 && !m_definition.ambient && currTime >= m_startTime )
    {
      updateVigilHard( currTime );
      if( m_status != EncounterStatus::ACTIVE )
        return;
    }
    if( m_status == EncounterStatus::ACTIVE && m_pTeri->getTerritoryTypeId() == 373 && !m_definition.ambient && currTime >= m_startTime )
    {
      updateTamTaraHard( currTime );
      if( m_status != EncounterStatus::ACTIVE )
        return;
    }
    if( m_status == EncounterStatus::ACTIVE && m_pTeri->getTerritoryTypeId() == 361 && !m_definition.ambient && currTime >= m_startTime )
      updateHullbreaker( currTime );
    if( m_status == EncounterStatus::ACTIVE && m_pTeri->getTerritoryTypeId() == 362 && currTime >= m_startTime )
      updateBrayfloxHard( currTime );
    if( m_status == EncounterStatus::ACTIVE && m_pTeri->getTerritoryTypeId() == 349 && currTime >= m_startTime )
      updateCopperbellHard( *this, m_lastTick > m_startTime ? m_lastTick - m_startTime : 0, elapsed );
    if( !m_jump.actor )
    {
      updateWaves( currTime );
      if( !m_jump.actor )
        updateActions( currTime );
    }
    if( m_definition.linkParticipants )
      assistParticipants();

    // Keep the opening ward until the first melee swing, measured from pull.
    if( m_status == EncounterStatus::ACTIVE && m_pTeri->getTerritoryTypeId() == 224 &&
        m_definition.key == "Ultima" && currTime >= m_startTime && elapsed >= 37000 )
    {
      if( auto ultima = getBNpc( 4305689 ); ultima && ultima->hasFlag( Entity::AutoAttackDisabled ) )
      {
        ultima->removeSingleStatusEffectById( 350 );
        ultima->removeFlag( Entity::AutoAttackDisabled );
      }
    }

    if( dtRange >= 1000 )
      refreshParticipants();

    if( m_definition.version == 31 )
    {
      bool complete = !m_bossBnpcs.empty() && m_nextWave == m_definition.waves.size();
      bool engaged = false;
      for( const auto& [ id, pBoss ] : m_bossBnpcs )
      {
        if( auto pTarget = pBoss->hateListGetHighest() )
        {
          engaged = true;
          if( m_status == EncounterStatus::IDLE && !m_definition.preserveDefeated )
          {
            onEnterRange( pBoss );
            if( pTarget->isPlayer() )
              onEnterRange( pTarget );
            start();
          }
        }
        if( pBoss->isAlive() && pBoss->getHpPercent() >= m_definition.retreatBelowPercent )
          complete = false;
      }
      if( complete )
      {
        // Give death and retreat triggers their final tick before freezing the timeline.
        m_pTimeline->update( currTime );
        if( !m_definition.retreatPhase.empty() )
        {
          if( !m_pTimeline->isPhaseActive( m_definition.retreatActor, m_definition.retreatPhase ) )
            m_pTimeline->requestPhaseTransition( m_definition.retreatActor, m_definition.retreatPhase );
          for( const auto& [ id, pBoss ] : m_bossBnpcs )
          {
            // Both Captain Madison fights end with a living boss. Credit
            // this successful transition once, before retreat clears hate.
            if( pBoss->isAlive() && pBoss->getTerritoryTypeId() == 157 )
            {
              const auto exp = dungeonBossBaseExp( 157, pBoss->getLayoutId() );
              auto instance = m_pTeri->getAsInstanceContent();
              if( exp && instance )
                for( const auto& actor : pBoss->getHateList() )
                {
                  auto player = actor->getAsPlayer();
                  if( player && player->isAlive() && instance->isPlayerBound( player->getId() ) &&
                      !OfflineParty::isCompanion( player->getId() ) && player->getTerritoryId() == pBoss->getTerritoryId() )
                    Common::Service< Manager::PlayerMgr >::ref().onMonsterKill( *player, *pBoss, exp );
                }
            }
            pBoss->hateListClear();
            pBoss->setState( Entity::BNpcState::Retreat );
          }
          m_retreatEnd = currTime + m_definition.retreatDurationMs;
        }
        setStatus( EncounterStatus::SUCCESS );
        return;
      }
      if( m_status == EncounterStatus::ACTIVE && !engaged )
      {
        setStatus( EncounterStatus::FAIL );
        return;
      }
    }

    if( m_pTimeline )
      m_pTimeline->update( currTime );

    // remove any players that have left the zone
    {
      std::set< Entity::PlayerPtr > toRemove;

      for( auto& pPlayer : m_playersInside )
        if( pPlayer->getTerritoryId() != m_pTeri->getGuId() )
          toRemove.emplace( pPlayer );

      for( auto& pPlayer : toRemove )
        removePlayer( pPlayer );
    }

    if( m_status == EncounterStatus::ACTIVE && m_playerList.empty() && m_playersInside.empty() )
    {
      // Unsealed linked packs can chase the party outside their spawn region.
      // Keep them engaged only while a living player in this territory has hate.
      bool pursuing = false;
      if( m_definition.version == 31 && !m_definition.hasLockout && m_definition.linkParticipants )
      {
        for( const auto& [ id, player ] : m_pTeri->getPlayers() )
        {
          if( !player || !player->isAlive() || player->getTerritoryId() != m_pTeri->getGuId() ||
              OfflineParty::isCompanion( player->getId() ) )
            continue;
          if( std::any_of( m_bossBnpcs.begin(), m_bossBnpcs.end(), [&]( const auto& entry ) {
                return entry.second->isAlive() && entry.second->hateListHasActor( player );
              } ) )
          {
            pursuing = true;
            break;
          }
        }
      }
      if( !pursuing )
        setStatus( EncounterStatus::IDLE );
    }

    if( m_status == EncounterStatus::ACTIVE && m_definition.hasLockout && !isLocked() && canBindActors() )
    {
      onLockout();
    }

    m_lastTick = currTime;
  }

  void Encounter::reset()
  {
    // Territory actors persist through a boss wipe, including defeated groups and opened doors.
    if( !m_pTimeline || m_definition.ambient || m_definition.preserveDefeated )
      return;
    clearOdinMarkers();
    m_retreatEnd = 0;
    m_vigilHard.reset();
    if( m_qarnHard )
      resetQarnHard();
    if( m_sastashaHard )
      resetSastashaHard();
    if( m_snow )
      resetSnowcloak();
    if( m_crypt )
      resetTamTaraHard();
    releaseStandstill();
    releaseCaptive();
    unbindActors();
    removeBNpcs( true );
    removeEObjs();
    removePlayers();
    m_actorsInside.clear();
    m_pTimeline->reset( shared_from_this() );
    m_pTimeline->setEncounter( nullptr );

    init();

    setEntranceEObjLocked( false );
    setExitEObjLocked( true );
  }

  void Encounter::removeBNpcs( bool removeBoss )
  {
    releaseSergeants( true );
    clearGungnir();
    for( const auto& [ key, slots ] : m_spawnSlots )
      for( auto id : slots )
        if( auto pChild = m_pTeri->getActiveBNpcByEntityId( id ); pChild && pChild->getTriggerOwnerId() == key.first &&
                                                                  pChild->getFateId() == m_definition.fate.id )
        {
          if( !pChild->getHateList().empty() )
            pChild->hateListClear();
          m_pTeri->removeActor( pChild );
        }
    m_spawnSlots.clear();
    m_pheromones.reset();
    m_reinforcementsAt = 0;
    m_chorusTarget.reset();
    m_chorusAt = m_orbMoveAt = 0;
    m_selfDestructs.clear();
    if( removeBoss )
      m_bossBnpcs.clear();
    m_actionStates.clear();

    for( auto it = m_bnpcs.begin(); it != m_bnpcs.end(); )
    {
      if( !removeBoss && m_retreatEnd && std::any_of( m_definition.participants.begin(), m_definition.participants.end(),
          [ & ]( const auto& actor ) { return actor.followsBoss && actor.layoutId == it->first; } ) )
      {
        it->second->setState( Entity::BNpcState::Retreat );
        ++it;
        continue;
      }
      if( !m_bossBnpcs.count( it->second->getId() ) )
      {
        if( it->second->getBoundEncounterId() == m_id )
          unbindActor( it->second );

        if( !it->second->getHateList().empty() )
          it->second->hateListClear();
        if( auto pAction = it->second->getCurrentAction() )
        {
          pAction->interrupt();
          it->second->setCurrentAction( nullptr );
        }
        it->second->cancelSubActors();
        if( m_pTeri->getActiveBNpcByEntityId( it->second->getId() ) == it->second )
          m_pTeri->removeActor( it->second );
        it = m_bnpcs.erase( it );
      }
      else
      {
        ++it;
      }
    }
  }

  uint64_t Encounter::getStartTime() const
  {
    return m_startTime;
  }

  void Encounter::setStartTime( uint64_t startTime )
  {
    m_startTime = startTime;
  }

  EncounterStatus Encounter::getStatus() const
  {
    return m_status;
  }

  void Encounter::setStatus( EncounterStatus status )
  {
    const auto oldStatus = m_status;
    m_status = status;

    if( oldStatus != status )
      onChangeStatus( oldStatus, status );
  }

  void Encounter::addBNpc( Entity::BNpcPtr pBNpc, bool bind )
  {
    m_bnpcs[ pBNpc->getLayoutId() ] = pBNpc;

    if( bind )
      bindActor( pBNpc );
  }

  bool Encounter::controlsSkills( const Entity::BNpc& actor ) const
  {
    // Route packs can own spawning and completion while leaving unlisted
    // rotations to the ordinary scheduler. Named encounter rules always win.
    if( getBNpc( actor.getLayoutId() ).get() == &actor )
      return !m_definition.useEnemySkills || m_definition.actions.count( actor.getBNpcNameId() );
    return m_definition.ambient && !m_definition.fate.id && m_definition.actions.count( actor.getBNpcNameId() );
  }

  void Encounter::applyCombatProfile( Entity::BNpc& actor ) const
  {
    if( actor.getFateId() != m_definition.fate.id || m_definition.combatProfiles.empty() ||
        ( !m_definition.ambient && !actor.getFateId() && getBNpc( actor.getLayoutId() ).get() != &actor ) )
      return;

    const auto nameId = actor.getBNpcNameId();
    const auto baseId = actor.getBNpcBaseId();
    auto it = m_definition.combatProfiles.find( { nameId, baseId, actor.getLayoutId() } );
    if( it == m_definition.combatProfiles.end() )
      it = m_definition.combatProfiles.find( { nameId, baseId, 0u } );
    if( it == m_definition.combatProfiles.end() )
      it = m_definition.combatProfiles.find( { nameId, 0u, 0u } );
    if( it != m_definition.combatProfiles.end() )
    {
      const auto& profile = it->second;
      actor.setCombatProfile( profile.autoAttackId, profile.range, profile.intervalMs );
      if( m_pTeri->getTerritoryTypeId() == 360 && baseId == 2720 && !actor.getSubActorCount() )
      {
        // Champion Lancers use the same four independent beams as Langloisiert.
        actor.createSubActors( { "Cross0", "Cross1", "Cross2", "Cross3" } );
        for( unsigned i = 0; i < 4; ++i )
          actor.getSubActor( "Cross" + std::to_string( i ) )->actorId = m_pTeri->getNextActorId();
      }
      // The same name can be shared by a roaming pack and a weaker boss add.
      if( profile.roamingHp && !actor.getDirectorId() && !actor.getTriggerOwnerId() && actor.getHp() == actor.getMaxHp() )
        actor.setEncounterHp( profile.roamingHp );
    }
  }

  Entity::BNpcPtr Encounter::getBNpc( uint32_t layoutId ) const
  {
    auto bnpc = m_bnpcs.find( layoutId );
    if( bnpc != std::end( m_bnpcs ) )
      return bnpc->second;

    return nullptr;
  }

  void Encounter::removeBNpc( uint32_t layoutId )
  {
    Entity::BNpcPtr pBNpc;
    if( auto it = m_bnpcs.find( layoutId ); it != m_bnpcs.end() )
      pBNpc = it->second;

    if( pBNpc )
      m_bossBnpcs.erase( pBNpc->getId() );
    m_bnpcs.erase( layoutId );

    if( pBNpc )
      unbindActor( pBNpc );
  }

  void Encounter::addPlayer( Entity::PlayerPtr pPlayer, bool bind )
  {
    m_playerList.emplace( pPlayer );

    if( bind )
      bindActor( pPlayer );
  }

  void Encounter::removePlayer( Entity::PlayerPtr pPlayer )
  {
    if( m_pCaptive.lock() == pPlayer )
      releaseCaptive();
    m_playerList.erase( pPlayer );
    m_playersInside.erase( pPlayer );
    unbindActor( pPlayer );
  }

  void Encounter::removePlayers()
  {
    std::set< Entity::PlayerPtr > toRemove = m_playersInside;
    for( auto& pPlayer : toRemove )
      removePlayer( pPlayer );

    m_playerList.clear();
    m_playersInside.clear();
  }

  const std::set< Entity::PlayerPtr >& Encounter::getPlayers() const
  {
    // todo: should this be playersInside?
    return m_playerList;
  }

  const std::set< Entity::PlayerPtr >& Encounter::getPlayersInside() const
  {
    return m_playersInside;
  }

  const std::set< Entity::GameObjectPtr >& Encounter::getActorsInside() const
  {
    return m_actorsInside;
  }

  TerritoryPtr Encounter::getTeriPtr()
  {
    return m_pTeri;
  }

  Event::DirectorPtr Encounter::getDirector()
  {
    return m_pDirector;
  }

  uint64_t Encounter::getLockoutTime() const
  {
    return m_lockoutTime;
  }

  bool Encounter::isLocked() const
  {
    return m_lockoutTime != 0;
  }

  void Encounter::onEnterRange( Entity::GameObjectPtr pActor )
  {
    // todo: FATE
    /*
     // FATEs
     if( m_type == EncounterType::Fate && !( pActor->getLevel() > m_requiredLevel + 9 ) )
       bindActor( pActor );
    //*/

    // todo: handle bnpcs from overworld that get converted to FATEs

    if( pActor->isPlayer() )
    {
      auto pPlayer = pActor->getAsPlayer();
      addPlayer( pPlayer, isLocked() );
      m_playersInside.emplace( pPlayer );

      // todo: (FATE) some FATEs change the bgm for the player on entering, handle this
      if( m_definition.bgmOnEnterRange != 0 )
      {

      }
    }
    else if( !pActor->isPlayer() && canBindActors() )
    {
      bindActor( pActor );
    }
    m_actorsInside.emplace( pActor );
  }

  void Encounter::onExitRange( Entity::GameObjectPtr pActor )
  {
    if( pActor->isPlayer() )
    {
      auto pPlayer = pActor->getAsPlayer();
      removePlayer( pPlayer );
      m_playersInside.erase( pPlayer );

      // todo: (FATE) restore teri idle/combat music
    }
    else if( pActor->isBattleNpc() )
    {
      auto pBNpc = pActor->getAsBNpc();
      // An add chasing a player across the arena boundary still belongs to
      // this fight. Unbinding it here makes companion attacks fail validation.
      if( pBNpc->getTerritoryId() != m_pTeri->getGuId() ||
          ( !isSpawnedParticipant( *pBNpc ) && getBNpc( pBNpc->getLayoutId() ) != pBNpc ) )
        unbindActor( pBNpc );
    }
    m_actorsInside.erase( pActor );
  }

  void Encounter::onChangeStatus( EncounterStatus oldStatus, EncounterStatus newStatus )
  {
    if( oldStatus == EncounterStatus::ACTIVE )
      clearOdinMarkers();
    if( oldStatus == EncounterStatus::ACTIVE && m_pTeri->getTerritoryTypeId() == 363 && !m_definition.ambient )
      resetLostCity();
    if( oldStatus == EncounterStatus::ACTIVE && m_qarnHard )
      resetQarnHard();
    if( oldStatus == EncounterStatus::ACTIVE && m_sastashaHard )
      resetSastashaHard();
    if( oldStatus == EncounterStatus::ACTIVE && m_snow )
      resetSnowcloak();
    if( oldStatus == EncounterStatus::ACTIVE )
      m_vigilHard.reset();
    if( oldStatus == EncounterStatus::ACTIVE && m_crypt )
      resetTamTaraHard();
    if( oldStatus == EncounterStatus::ACTIVE && m_pTeri->getTerritoryTypeId() == 361 && !m_definition.ambient )
      resetHullbreaker();
    if( oldStatus == EncounterStatus::ACTIVE && m_pTeri->getTerritoryTypeId() == 360 )
    {
      auto mammet = getBNpc( 4620352 );
      auto beast = getBNpc( 4600223 );
      if( mammet || beast )
      {
        std::set< Entity::GameObjectPtr > players;
        for( const auto& [ id, player ] : m_pTeri->getPlayers() )
        {
          players.insert( player );
          OfflineParty::addActionTargets( *player, players, false, false );
        }
        for( const auto& actor : players )
          if( auto player = actor->getAsPlayer() )
          {
            if( mammet )
              player->removeSingleStatusEffectById( 169, mammet->getId() );
            if( beast )
            {
              player->removeSingleStatusEffectById( 476 );
              player->removeSingleStatusEffectById( 435, beast->getId() );
              player->removeSingleStatusEffectById( 202, beast->getId() );
            }
          }
      }
      releaseStandstill();
      m_halatali = {};
    }
    if( newStatus == EncounterStatus::FAIL )
    {
      // todo: reset(), init() will just clear the failTime anyway so should this be here?
      m_failTime = Common::Util::getTimeMs();
      // todo: FATEs should just despawn rather than reset

      // send no longer sealed message
      if( m_definition.placeName != 0 && isLocked() )
        if( auto pInstance = m_pTeri->getAsInstanceContent() )
          for( auto [ id, pPlayer ] : m_pTeri->getPlayers() )
            pInstance->sendEventLogMessage( *pPlayer, *pInstance, static_cast< uint32_t >( EncounterLogMessage::IsNoLongerSealed ), { m_definition.placeName } );

      // send bgm reset
      if( m_definition.bgmToRestore != 0 )
        if( auto pInstance = m_pTeri->getAsInstanceContent() )
          pInstance->setCurrentBGM( m_definition.bgmToRestore );

      reset();
    }
    else if( newStatus == EncounterStatus::SUCCESS )
    {
      releaseCaptive();
      unbindActors();

      // send no longer sealed message
      if( m_definition.placeName != 0 && isLocked() )
        if( auto pInstance = m_pTeri->getAsInstanceContent() )
          for( auto [ id, pPlayer ] : m_pTeri->getPlayers() )
            pInstance->sendEventLogMessage( *pPlayer, *pInstance, static_cast< uint32_t >( EncounterLogMessage::IsNoLongerSealed ), { m_definition.placeName } );


      auto bgmToRestore = m_definition.bgmOnFinishTeri != 0 ? m_definition.bgmOnFinishTeri : m_definition.bgmToRestore;
      // send bgm
      if( bgmToRestore != 0 )
      {
        if( auto pInstance = m_pTeri->getAsInstanceContent() )
          pInstance->setCurrentBGM( bgmToRestore );
      }

      m_finishTime = Common::Util::getTimeMs();
      m_lockoutTime = 0;

      // todo: despawn entrance eobjs?
      setEntranceEObjLocked( false );
      setExitEObjLocked( false );

      runLifecycle( "onSuccess" );

      // Release surviving adds to the territory without interrupting combat.
      for( const auto& actor : m_definition.participants )
      {
        if( !actor.remainOnSuccess )
          continue;

        if( auto pActor = getBNpc( actor.layoutId ); pActor && pActor->isAlive() )
          removeBNpc( actor.layoutId );
      }

      for( const auto& [ id, pBNpc ] : m_bnpcs )
        pBNpc->cancelSubActors();
      removeBNpcs();
      removeEObjs();
    }
    else if( newStatus == EncounterStatus::IDLE )
    {
      // send no longer sealed message
      if( m_definition.placeName != 0 && isLocked() )
        if( auto pInstance = m_pTeri->getAsInstanceContent() )
          for( auto [ id, pPlayer ] : m_pTeri->getPlayers() )
            pInstance->sendEventLogMessage( *pPlayer, *pInstance, static_cast< uint32_t >( EncounterLogMessage::IsNoLongerSealed ), { m_definition.placeName } );

      // send bgm reset
      if( m_definition.bgmToRestore != 0 )
        if( auto pInstance = m_pTeri->getAsInstanceContent() )
          pInstance->setCurrentBGM( m_definition.bgmToRestore );

      reset();
    }
    else if( newStatus == EncounterStatus::ACTIVE )
    {
      m_startTime = Common::Util::getTimeMs();
      runLifecycle( "onActivate" );

      if( m_definition.hasLockout && m_definition.placeName != 0 )
        if( auto pInstance = m_pTeri->getAsInstanceContent() )
          for( auto [ id, pPlayer ] : m_pTeri->getPlayers() )
            pInstance->sendEventLogMessage( *pPlayer, *pInstance, static_cast< uint32_t >( EncounterLogMessage::WillBeSealed ), { m_definition.placeName } );

      if( m_definition.bgmInCombat != 0 )
        if( auto pInstance = m_pTeri->getAsInstanceContent() )
          pInstance->setCurrentBGM( m_definition.bgmInCombat );
    }
  }

  void Encounter::onLockout()
  {
    // The party can cross the entrance during the last range polling interval.
    refreshParticipants();
    m_playerList = m_playersInside;

    for( auto& pActor : m_actorsInside )
      bindActor( pActor );
    for( const auto& [ layoutId, pBNpc ] : m_bnpcs )
      bindActor( pBNpc );
    for( const auto& [ key, slots ] : m_spawnSlots )
      for( auto id : slots )
        if( auto child = m_pTeri->getActiveBNpcByEntityId( id ); child && child->isAlive() && child->getTriggerOwnerId() == key.first )
          bindActor( child );

    if( m_definition.placeName != 0 )
      if( auto pInstance = m_pTeri->getAsInstanceContent() )
       for( auto [ id, pPlayer ] : m_pTeri->getPlayers() )
          pInstance->sendEventLogMessage( *pPlayer, *pInstance, static_cast< uint32_t >( EncounterLogMessage::IsSealed ), { m_definition.placeName } );

    setEntranceEObjLocked( true );
    setExitEObjLocked( true );
    m_lockoutTime = Common::Util::getTimeMs();
  }

  void Encounter::setEntranceEObjLocked( bool locked )
  {
    for( auto& eobj : m_entranceEObjs )
    {
      Entity::EventObjectPtr pEObj = eobj.second;

      if( pEObj )
      {
      if( locked )
        pEObj->setCollisionSurface( Common::Navi::Surface::ArenaSeal );
      pEObj->setBarrier( locked );
      }
    }
  }

  void Encounter::setExitEObjLocked( bool locked )
  {
    for( auto& eobj : m_exitEObjs )
    {
      Entity::EventObjectPtr pEObj = eobj.second;

      if( pEObj )
      {
      if( locked )
        pEObj->setCollisionSurface( Common::Navi::Surface::ArenaSeal );
      pEObj->setBarrier( locked );
      }
    }
  }

  bool Encounter::Polygon::contains( const Common::Vector3& pos ) const
  {
    if( pos.y < minY || pos.y > maxY )
      return false;
    auto inside = [&]( const std::vector< Point2D >& ring ) {
      if( ring.size() < 3 )
        return false;
      bool odd = false;
      for( size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++ )
      {
        const auto& a = ring[ j ];
        const auto& b = ring[ i ];
        const auto cross = ( b.x - a.x ) * ( pos.z - a.z ) - ( b.z - a.z ) * ( pos.x - a.x );
        if( std::abs( cross ) <= 0.0001f && pos.x >= std::min( a.x, b.x ) && pos.x <= std::max( a.x, b.x ) &&
            pos.z >= std::min( a.z, b.z ) && pos.z <= std::max( a.z, b.z ) )
          return true;
        if( ( a.z > pos.z ) != ( b.z > pos.z ) && ( cross > 0 ) == ( b.z > a.z ) )
          odd = !odd;
      }
      return odd;
    };
    return inside( points ) && std::none_of( holes.begin(), holes.end(), inside );
  }

  bool Encounter::isPositionInside( const Common::Vector3& pos ) const
  {
    switch( m_definition.shape )
    {
      case EncounterShape::CYLINDER:
      {
        auto radius = m_definition.position2.x;
        auto height = m_definition.position2.y;

        auto distance = Common::Util::distance2D( m_position.x, m_position.z, pos.x, pos.z );
        auto dY = std::fabs( m_position.y - pos.y );

        return distance <= radius && dY <= height;
      }
      break;
      case EncounterShape::BOX:
      {
        auto min = m_definition.position;
        auto max = m_definition.position2;

        return ( pos.x >= min.x && pos.x <= max.x ) &&
               ( pos.y >= min.y && pos.y <= max.y ) &&
               ( pos.z >= min.z && pos.z <= max.z );
      }
      break;
      case EncounterShape::POLYGON:
      {
        if( m_regions.empty() )
          return m_hull.contains( pos );
        return std::any_of( m_regions.begin(), m_regions.end(), [&]( const auto& region ) { return region.contains( pos ); } );
      }
      break;
      default:
        break;
    }
    return false;
  }

  Entity::EventObjectPtr Encounter::getEObjByBaseId( uint32_t baseId ) const
  {
    for( const auto& eobj : m_eobjs )
      if( eobj.second->getBaseId() == baseId )
        return eobj.second;

    return nullptr;
  }

  Entity::EventObjectPtr Encounter::getEObjByName( const std::string& name ) const
  {
    auto it = m_eobjs.find( name );
    if( it != m_eobjs.end() )
      return it->second;

    return nullptr;
  }

  void Encounter::removeEObj( Entity::EventObjectPtr pEObj )
  {
    m_entranceEObjs.erase( pEObj->getName() );
    m_exitEObjs.erase( pEObj->getName() );
    m_eobjs.erase( pEObj->getName() );

    unbindActor( pEObj );

    // todo: remove eobjs/reset their state?
    /*
    if( auto it = m_setupEObjs.find( pEObj->getName() ); it != m_setupEObjs.end() )
    {
      auto status = getStatus();
      auto flag = static_cast< uint8_t >( it->second.entityRemoveFlag );
      constexpr auto SuccessFlag = static_cast< uint8_t >( EncounterEntityRemoveFlag::OnSuccess );
      constexpr auto FailFlag = static_cast< uint8_t >( EncounterEntityRemoveFlag::OnFail );

      if( ( status == EncounterStatus::SUCCESS && flag & SuccessFlag ) || ( status == EncounterStatus::FAIL && flag & FailFlag ) )
      {
        pEObj->setPermissionInvisibility( it->second.permissionInvisibility );
        // todo: this doesnt despawn eobjs client side?
        // m_pTeri->removeActor( pEObj );
      }
    }
    //*/
  }

  void Encounter::removeEObjs()
  {
    std::map< std::string, Entity::EventObjectPtr > toRemove = m_eobjs;
    
    for( auto& eobj : toRemove )
    {
      auto pEObj = eobj.second;

      unbindActor( pEObj );
      if( !m_definition.objectBindings.count( eobj.first ) )
        removeEObj( pEObj );
    }

    m_entranceEObjs.clear();
    m_exitEObjs.clear();
    m_eobjs.clear();
  }

  bool Encounter::canBindActors() const
  {
    auto elapsed = Common::Util::getTimeMs() - m_startTime;

    return ( m_status == EncounterStatus::ACTIVE && m_startTime > 0 && m_definition.hasLockout && elapsed >= m_definition.lockoutDelayMs );
  }

  void Encounter::bindActor( Entity::GameObjectPtr pActor )
  {
    pActor->setBoundEncounterId( m_id );
    m_boundActors.emplace( pActor );

    /*
     auto pChara = pActor->getAsChara();
     auto pPlayer = pActor->getAsPlayer();

     if( pChara && pChara->getPet() )
       bindActor( pChara->getPet() );

     if( pPlayer && pPlayer->getCompanion() )
       bindActor( pChara->getCompanion() );
    //*/
  }

  void Encounter::unbindActor( Entity::GameObjectPtr pActor )
  {
    if( pActor->getBoundEncounterId() == m_id )
      pActor->setBoundEncounterId( 0 );

    m_boundActors.erase( pActor );

    /*
     auto pChara = pActor->getAsChara();
     auto pPlayer = pActor->getAsPlayer();

     if( pChara && pChara->getPet() )
       unbindActor( pChara->getPet() );

     if( pPlayer && pPlayer->getCompanion() )
       unbindActor( pChara->getCompanion() );
    //*/
  }

  void Encounter::unbindActors()
  {
    for( auto& pActor : m_boundActors )
      pActor->setBoundEncounterId( 0 );

    m_boundActors.clear();
  }

  bool Encounter::isActorBound( Entity::GameObjectPtr pActor ) const
  {
    return m_boundActors.find( pActor ) != m_boundActors.end();
  }

  bool Encounter::callMechanic( const std::string& name, const std::string& func, nlohmann::json& args )
  {
    return m_pTimeline && m_pTimeline->callMechanic( name, func, args );
  }

  void Encounter::setPos( const Common::Vector3& pos )
  {
    m_position = pos;
  }

  Common::Vector3 Encounter::getPos() const
  {
    return m_position;
  }

  void Encounter::setTimelinePack( const std::string& path )
  {
    m_pTimeline = TimelinePack::createTimelinePack( path );

    if( m_pTimeline )
    {
      m_pTimeline->setEncounter( shared_from_this() );
      Logger::info( "Encounter::setTimelinePack {} set TimelinePack to {}", m_definition.key, path );
    }
    else
    {
      Logger::info( "Encounter::setTimelinePack {} unable to find Timeline by path: {}", m_definition.key, path );
    }
  }

  void Encounter::setTimelinePack( TimelinePackPtr pTimelinePack )
  {
    m_pTimeline = pTimelinePack;

    if( m_pTimeline )
    {
      m_pTimeline->setEncounter( shared_from_this() );
      Logger::info( "Encounter::setTimelinePack {} set TimelinePack to {}", m_definition.key, m_pTimeline->getPath() );
    }
    else
    {
      Logger::info( "Encounter::setTimelinePack {} unset TimelinePack", m_definition.key );
    }
  }

  TimelinePackPtr Encounter::getTimelinePack()
  {
    return m_pTimeline;
  }

  void Encounter::refreshParticipants()
  {
    // Virtual party members inherit their owner's binding in OfflineParty.
    // Counting those actors as separate players can prevent a wipe reset.
    std::set< Entity::GameObjectPtr > candidates;
    for( const auto& [ id, player ] : m_pTeri->getPlayers() )
      if( player && isPositionInside( player->getPos() ) )
        candidates.emplace( player );
    for( const auto& [ id, npc ] : m_pTeri->getBNpcs() )
      if( npc && ( !npc->getBoundEncounterId() || npc->getBoundEncounterId() == m_id ) && isPositionInside( npc->getPos() ) )
        candidates.emplace( npc );
    handleInRangeActors( candidates );
  }

  void Encounter::handleInRangeActors( const std::set< Entity::GameObjectPtr >& inRange )
  {
    for( auto& pActor : inRange )
    {
      if( !m_actorsInside.count( pActor ) && isPositionInside( pActor->getPos() ) )
      {
        onEnterRange( pActor );
      }
    }

    auto tmpActorsInside = m_actorsInside;
    for( auto& pActor : tmpActorsInside )
    {
      if( pActor->getTerritoryId() != m_pTeri->getGuId() || !isPositionInside( pActor->getPos() ) )
      {
        onExitRange( pActor );
      }
    }

    m_lastRangeTick = Common::Util::getTimeMs();
  }

  bool Encounter::loadEncounterShape( const std::string& path )
  {
    auto fmtPath = fmt::format( std::string( "data/encounterShapes/{}.json" ), path );
    nlohmann::json json;
    std::ifstream f( fmtPath );

    try
    {
      if( !f.good() )
        throw std::runtime_error( "file missing" );
      f >> json;
      auto ring = []( const nlohmann::json& vertices ) {
        std::vector< Point2D > points;
        for( const auto& vertex : vertices )
          points.push_back( { vertex.at( 0 ).get< float >(), vertex.at( 1 ).get< float >() } );
        if( points.size() < 3 )
          throw std::runtime_error( "polygon needs at least three vertices" );
        return points;
      };
      auto read = [&]( const nlohmann::json& item ) {
        Polygon region;
        region.points = ring( item.at( "clippedHull2D" ) );
        if( item.contains( "holes" ) )
          for( const auto& hole : item.at( "holes" ) )
            region.holes.emplace_back( ring( hole ) );
        const auto& y = item.at( "yRange" );
        region.minY = y.at( 0 ).get< float >();
        region.maxY = y.at( 1 ).get< float >();
        if( region.minY > region.maxY )
          throw std::runtime_error( "invalid arena height range" );
        return region;
      };
      m_hull = read( json );
      const auto& anchor = json.at( "anchor" );
      m_hull.anchor = { anchor.at( 0 ).get< float >(), anchor.at( 1 ).get< float >(), anchor.at( 2 ).get< float >() };
      m_regions.clear();
      if( json.contains( "regions" ) )
        for( const auto& item : json.at( "regions" ) )
          m_regions.push_back( read( item ) );
      if( !isPositionInside( m_hull.anchor ) )
        throw std::runtime_error( "anchor outside arena" );
      return true;
    }
    catch( const std::exception& e )
    {
      Logger::error( "Encounter shape {} failed validation: {}", path, e.what() );
      return false;
    }
  }
}
