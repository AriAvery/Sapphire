#include "FateMgr.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>

#include <Actor/Player.h>
#include <Event/EventDefs.h>
#include <Exd/ExdData.h>
#include <Manager/EventMgr.h>
#include <Network/CommonActorControl.h>
#include <Network/Util/FatePacket.h>
#include <Network/Util/PacketUtil.h>
#include <Random/RNGMgr.h>
#include <Util/Util.h>
#include <xiv_offline/OfflineParty.h>

using namespace Sapphire;
using namespace Sapphire::Network::ActorControl;
using namespace Sapphire::Network::Util::Packet;

namespace Sapphire::World::Manager
{
  namespace
  {
    constexpr uint64_t UpdateIntervalMs = 250;
    constexpr uint64_t ResultDelayMs = 1000;

    // The twelve Steel Reign locations are alternate sites for one world boss.
    std::atomic< uint64_t > nextSteelReign{ 0 };

    bool isSteelReign( uint16_t id )
    {
      return id >= 196 && id <= 207;
    }
  }// namespace

  FateMgr::Rotation FateMgr::Rotation::load( const std::string& path )
  {
    if( !std::filesystem::exists( path ) )
      return {};

    std::ifstream input( path );
    const auto data = nlohmann::json::parse( input );
    const auto& maxActive = data.at( "maxActive" );
    const auto& interval = data.at( "intervalMs" );
    const auto& allowance = data.at( "levelAllowance" );
    if( !maxActive.is_number_integer() || maxActive <= 0 || maxActive > UINT16_MAX ||
        !interval.is_number_integer() || interval < UpdateIntervalMs || interval > UINT32_MAX ||
        !allowance.is_number_integer() || allowance < 0 || allowance > UINT8_MAX )
      throw std::invalid_argument( "Invalid FATE rotation settings" );
    return { maxActive.get< size_t >(), interval.get< uint32_t >(), allowance.get< uint8_t >() };
  }

  FateMgr::FateMgr( Sapphire::Territory& territory ) : m_territory( territory )
  {
    const auto folder = "fates/" + territory.getInternalName() + "/";
    const auto path = "data/encounterTimelines/fates/" + territory.getInternalName() + ".json";
    try
    {
      m_rotation = Rotation::load( path );
    } catch( const std::exception& e )
    {
      Logger::error( "Cannot load {}: {}. Using default FATE rotation.", path, e.what() );
    }
    for( const auto& file : std::filesystem::directory_iterator( "data/encounterTimelines/" + folder ) )
    {
      if( !file.is_regular_file() || file.path().extension() != ".json" )
        continue;

      try
      {
        Fate fate{};
        fate.definition = Encounter::EncounterDefinition::load( folder + file.path().stem().string() );
        if( const auto& collection = fate.config().collection )
        {
          auto pItem = Common::Service< Data::ExdData >::ref().getRow< Excel::EventItem >( collection->item );
          if( !pItem || !pItem->data().StackMax )
            throw std::invalid_argument( "Invalid FATE collection item" );
          fate.stackMax = pItem->data().StackMax;
        }
        const auto id = fate.config().id;
        if( !id )
          throw std::invalid_argument( "Missing FATE id" );
        auto [ it, inserted ] = m_fates.try_emplace( id, std::move( fate ) );
        if( !inserted )
          throw std::invalid_argument( "Duplicate FATE id" );
        if( !it->second.config().enabled )
          continue;
        for( const auto& actor : it->second.definition.participants )
          if( actor.reserveLayout )
            m_territory.reserveBNpcLayout( actor.layoutId );
      } catch( const std::exception& e )
      {
        Logger::error( "Cannot load FATE {}: {}", file.path().string(), e.what() );
      }
    }
    Logger::info( "Loaded {} FATEs for {}", m_fates.size(), territory.getInternalName() );
  }

  bool FateMgr::eligible( const Fate& fate, uint64_t time ) const
  {
    if( !fate.config().enabled || fate.pEncounter || time < fate.nextStart )
      return false;
    if( isSteelReign( fate.config().id ) && time < nextSteelReign.load() )
      return false;
    return std::none_of( m_fates.begin(), m_fates.end(), [ & ]( const auto& entry ) {
      return entry.second.pEncounter && fate.overlaps( entry.second );
    } );
  }

  void FateMgr::roll( uint64_t time, size_t active )
  {
    if( time < m_nextRoll || active >= m_rotation.maxActive )
      return;

    m_nextRoll = time + m_rotation.intervalMs;
    const auto& players = m_territory.getPlayers();
    std::vector< Fate* > candidates;
    bool preferNearby = false;
    for( auto& [ id, fate ] : m_fates )
    {
      if( !eligible( fate, time ) )
        continue;

      const bool nearby = !active && std::any_of( players.begin(), players.end(), [ & ]( const auto& entry ) {
        const auto level = entry.second->getLevel();
        return fate.config().level <= level + m_rotation.levelAllowance && level <= fate.config().syncLevel;
      } );
      if( nearby && !preferNearby )
      {
        candidates.clear();
        preferNearby = true;
      }
      if( nearby || !preferNearby )
        candidates.push_back( &fate );
    }
    if( candidates.empty() )
      return;

    auto& rng = Common::Service< Common::Random::RNGMgr >::ref();
    const auto index = rng.getRandGenerator< size_t >( 0, candidates.size() - 1 ).next();
    auto& chosen = *candidates[ index ];
    if( isSteelReign( chosen.config().id ) )
    {
      // Territory updates can race after the eligibility check.
      auto previous = nextSteelReign.load();
      const uint64_t until = time + chosen.config().cooldown * 1000ULL;
      if( time < previous || !nextSteelReign.compare_exchange_strong( previous, until ) )
        return;
      activate( chosen, time );
      if( !chosen.pEncounter )
      {
        auto expected = until;
        nextSteelReign.compare_exchange_strong( expected, previous );
      }
      return;
    }
    activate( chosen, time );
  }

  void FateMgr::activate( Fate& fate, uint64_t time )
  {
    if( fate.pEncounter )
      return;

    try
    {
      fate.pEncounter = std::make_shared< Encounter::Encounter >( m_territory.shared_from_this(), nullptr, fate.definitionForRun() );
      fate.started = time;
      fate.startEpoch = fate.config().start == Encounter::FateStart::Immediate ? Common::Util::getTimeSeconds() : 0;
      fate.status = Common::FateStatus::Starting;
      fate.finished = 0;
      fate.failed = false;
      fate.progress = 0;
      fate.completed = 0;
      fate.escortDeadline = 0;
      // The client must see CreateFate before the first timeline actor.
      for( const auto& [ playerId, pPlayer ] : m_territory.getPlayers() )
        updatePlayer( fate, *pPlayer );
      fate.status = Common::FateStatus::Preparing;
      fate.pEncounter->init();
    } catch( const std::exception& e )
    {
      remove( fate );
      fate.nextStart = time + fate.config().cooldown * 1000ULL;
      Logger::error( "Cannot prepare FATE {}: {}", fate.definition.key, e.what() );
      return;
    }
    if( fate.config().start == Encounter::FateStart::Immediate )
    {
      start( fate, time );
      return;
    }

    for( const auto& [ id, pPlayer ] : m_territory.getPlayers() )
    {
      if( fate.participants.count( id ) )
      {
        sendFateTransition( *pPlayer, fate );
      }
    }
  }

  void FateMgr::start( Fate& fate, uint64_t time )
  {
    if( fate.status != Common::FateStatus::Preparing || !fate.isOpen( time ) )
      return;

    fate.started = time;
    if( !fate.startEpoch )
    {
      fate.startEpoch = Common::Util::getTimeSeconds();
    }
    fate.status = Common::FateStatus::Active;
    try
    {
      fate.pEncounter->update( time );
      if( fate.config().collection )
        fate.spawnCollection();
    } catch( const std::exception& e )
    {
      Logger::error( "Cannot start FATE {}: {}", fate.definition.key, e.what() );
      finish( fate, time, false );
      remove( fate );
      return;
    }

    Logger::info( "FATE {} ({}) started for {} seconds", fate.config().id, fate.definition.name, fate.config().duration );
    for( const auto& [ id, pPlayer ] : m_territory.getPlayers() )
    {
      if( !fate.participants.count( id ) )
      {
        continue;
      }
      sendFateTransition( *pPlayer, fate );
      if( fate.isInitialized( id ) )
      {
        sendFateProgress( *pPlayer, fate.config().id, fate.progress );
      }
    }
  }

  void FateMgr::update( uint64_t time )
  {
    if( time < m_nextUpdate )
      return;
    m_nextUpdate = time + UpdateIntervalMs;
    const auto& players = m_territory.getPlayers();
    if( players.empty() )
      return;

    size_t active = 0;
    for( auto& [ id, fate ] : m_fates )
    {
      if( !fate.pEncounter )
        continue;
      if( fate.finished )
      {
        if( time >= fate.finished + ResultDelayMs )
          remove( fate );
        continue;
      }
      if( !fate.isOpen( time ) )
      {
        const bool success = !fate.failed && fate.completed >= fate.config().goal;
        const bool waitForResult = success && !fate.deliveryDeadline;
        finish( fate, time, success );
        if( !waitForResult )
        {
          remove( fate );
        }
        continue;
      }

      ++active;
      if( fate.status == Common::FateStatus::Active )
        fate.updateObjective( time );

      bool nearby = false;
      for( const auto& [ playerId, pPlayer ] : players )
      {
        updatePlayer( fate, *pPlayer );
        if( fate.status == Common::FateStatus::Preparing && fate.config().start == Encounter::FateStart::Proximity &&
            fate.isInitialized( playerId ) && pPlayer->isAlive() && fate.inRange( *pPlayer ) )
          nearby = true;
      }
      if( nearby )
        start( fate, time );
    }
    roll( time, active );
  }

  void FateMgr::handleCommand( Entity::Player& player, uint16_t command, uint32_t id, uint32_t value )
  {
    const auto now = Common::Util::getTimeMs();
    if( command == PacketCommand::FATE_INIT_CHARACTER_RETURN )
    {
      auto pNpc = m_territory.getActiveBNpcByEntityId( id );
      if( !pNpc )
        return;
      auto it = m_fates.find( pNpc->getFateId() );
      if( it == m_fates.end() )
        return;
      auto& fate = it->second;
      if( fate.config().collection && fate.isOpen( now ) && fate.isInitialized( player.getId() ) &&
          fate.pEncounter->getBNpc( fate.config().startLayout ) == pNpc )
        sendFateActor( player, fate, id );
      return;
    }
    if( !id || id > UINT16_MAX )
      return;
    auto it = m_fates.find( static_cast< uint16_t >( id ) );
    if( it == m_fates.end() )
      return;

    auto& fate = it->second;
    auto participant = fate.participants.find( player.getId() );
    if( participant == fate.participants.end() || !fate.isOpen( now ) )
      return;
    if( command == PacketCommand::FATE_INIT_RETURN || command == PacketCommand::FATE_SYNC_CONTEXT_WORK )
    {
      participant->second.initialized = true;
      sendFateContext( player, fate );
      updatePlayer( fate, player );
      return;
    }

    if( !participant->second.initialized )
      return;
    if( command == PacketCommand::FATE_START && fate.status == Common::FateStatus::Preparing && fate.canInteract( player, now ) )
    {
      auto pNpc = fate.getStarter( player );
      if( pNpc && pNpc->getId() == value )
        start( fate, now );
    }
    else if( command == PacketCommand::FATE_LEVEL_SYNC )
    {
      if( value == 1 && player.isAlive() && fate.inRange( player ) && player.getLevel() > fate.config().syncLevel &&
          !player.getLevelSync() && !player.getFateId() )
        setParticipation( player, it->first, fate.config().syncLevel );
      else if( !value && player.getFateId() == id && participant->second.synced )
        setParticipation( player, 0, 0 );
    }
  }

  void FateMgr::updatePlayer( Fate& fate, Entity::Player& player )
  {
    if( !player.isLoadingComplete() || OfflineParty::isCompanion( player.getId() ) )
      return;
    const auto id = fate.config().id;
    if( m_directorPlayers.insert( player.getId() ).second )
      sendActorControlSelf( player, player.getId(), DirectorInit, Common::FATE_DIRECTOR_ID, UINT16_MAX );
    if( fate.participants.try_emplace( player.getId() ).second )
    {
      if( fate.status == Common::FateStatus::Starting )
      {
        sendFateTransition( player, fate );
      }
      sendActorControlSelf( player, player.getId(), CreateFate, id );
    }
    if( !fate.isInitialized( player.getId() ) )
      return;

    if( player.getFateId() == id )
    {
      if( !fate.inRange( player ) || player.getEffectiveLevel() > fate.config().syncLevel )
        setParticipation( player, 0, 0 );
    }
    else if( !player.getFateId() && player.getLevel() <= fate.config().syncLevel && fate.inRange( player ) )
      setParticipation( player, id, 0 );
  }

  void FateMgr::setParticipation( Entity::Player& player, uint16_t id, uint8_t syncLevel )
  {
    const auto previous = player.getFateId();
    if( previous == id )
      return;

    bool changeSync = false;
    if( previous )
    {
      auto it = m_fates.find( previous );
      if( it != m_fates.end() )
      {
        auto participant = it->second.participants.find( player.getId() );
        if( participant != it->second.participants.end() && participant->second.synced )
        {
          changeSync = player.getLevelSync() == it->second.config().syncLevel;
          participant->second.synced = false;
        }
      }
      for( const auto& [ entityId, pNpc ] : m_territory.getBNpcs() )
      {
        if( pNpc->getFateId() != previous )
          continue;
        for( const auto& pTarget : pNpc->getHateList() )
        {
          auto pMember = pTarget->getAsPlayer();
          if( pMember && ( pMember->getId() == player.getId() ||
                           ( player.getPartyId() && OfflineParty::isCompanion( pMember->getId() ) && pMember->getPartyId() == player.getPartyId() ) ) )
            pNpc->hateListRemove( pTarget );
        }
      }
    }
    player.setFateId( id );
    if( syncLevel )
    {
      m_fates.at( id ).participants.at( player.getId() ).synced = true;
      changeSync = true;
    }
    if( changeSync )
    {
      player.setLevelSync( syncLevel );
      player.calculateStats();
      sendActorControlSelf( player, player.getId(), SetLevelSync, syncLevel, player.getId() );
      sendBaseParams( player );
      sendStatusUpdate( player );
      sendHudParam( player );
    }
    OfflineParty::syncLevels( player );
  }

  void FateMgr::interact( Entity::Player& player )
  {
    if( !player.isAlive() || player.getEventCount() )
      return;
    auto& eventMgr = Common::Service< EventMgr >::ref();
    for( auto& [ id, fate ] : m_fates )
    {
      if( !fate.config().collection || !fate.canInteract( player, Common::Util::getTimeMs() ) )
        continue;
      auto pNpc = fate.getStarter( player );
      if( !pNpc )
        continue;
      eventMgr.eventStart( player, pNpc->getId(), Common::FATE_DIRECTOR_ID, Event::EventHandler::Talk, 0, 0 );
      fate.onTalk( player, pNpc->getId() );
      eventMgr.checkEvent( player, Common::FATE_DIRECTOR_ID );
      return;
    }
    sendChat( player, Common::ChatType::SystemMessage, "Move closer to the FATE collector." );
  }

  void FateMgr::onTalk( Entity::Player& player, uint32_t actorId )
  {
    auto id = player.getFateId();
    if( !id )
    {
      auto pNpc = m_territory.getActiveBNpcByEntityId( actorId );
      if( !pNpc )
        return;
      id = pNpc->getFateId();
    }
    if( auto it = m_fates.find( id ); it != m_fates.end() )
      it->second.onTalk( player, actorId );
  }

  void FateMgr::onCollect( Entity::Player& player, uint32_t actorId )
  {
    if( auto it = m_fates.find( player.getFateId() ); it != m_fates.end() )
      it->second.collect( player, actorId, Common::Util::getTimeMs() );
  }

  void FateMgr::onYield( Entity::Player& player, uint16_t scene, uint8_t resumeId, uint8_t count, const std::vector< uint32_t >& results )
  {
    auto pEvent = player.getEvent( Common::FATE_DIRECTOR_ID );
    if( scene != Fate::Request || !pEvent || !pEvent->hasPlayedScene() )
      return;
    // EventPlayPacket consumes the parameter values. The scene key remains until
    // the first yield, and the event's actor identifies the original collector.
    if( !pEvent->getScenePlayParams()->params.erase( scene ) )
      return;

    auto it = m_fates.find( player.getFateId() );
    const bool accepted = !resumeId && count == 2 && results.size() >= 2 && it != m_fates.end() &&
                          it->second.deliver( player, static_cast< uint32_t >( pEvent->getActorId() ),
                                              results[ 0 ], results[ 1 ], Common::Util::getTimeMs() );
    Common::Service< EventMgr >::ref().resumeScene( player, Common::FATE_DIRECTOR_ID, scene, accepted ? 0 : 1, {} );
  }

  const Fate* FateMgr::activeFate( uint16_t id ) const
  {
    auto it = m_fates.find( id );
    if( it == m_fates.end() )
      return nullptr;
    const auto& fate = it->second;
    if( fate.status != Common::FateStatus::Active || fate.deliveryDeadline || !fate.isOpen( Common::Util::getTimeMs() ) )
      return nullptr;
    return &fate;
  }

  void FateMgr::onDeath( Entity::BNpc& npc )
  {
    if( auto it = m_fates.find( npc.getFateId() ); it != m_fates.end() )
      it->second.onDeath( npc, Common::Util::getTimeMs() );
  }

  void FateMgr::finish( Fate& fate, uint64_t time, bool success )
  {
    if( !fate.pEncounter || fate.finished )
      return;
    fate.finished = time;
    fate.nextStart = time + fate.config().cooldown * 1000ULL;
    const bool started = fate.status == Common::FateStatus::Active;
    const bool inGracePeriod = fate.deliveryDeadline != 0;
    if( started )
    {
      fate.status = success ? Common::FateStatus::Completed : Common::FateStatus::Failed;
      // Every player in the territory has a context, even if they never joined.
      fate.previousContributors = 0;
      if( success )
      {
        fate.previousContributors = std::count_if( fate.participants.begin(), fate.participants.end(), []( const auto& entry ) {
          return entry.second.credit > 0;
        } );
      }
    }
    if( fate.config().collection )
      fate.clearCollection();
    for( const auto& [ id, pPlayer ] : m_territory.getPlayers() )
    {
      if( fate.isInitialized( id ) )
      {
        if( fate.config().collection )
        {
          sendFateInventory( *pPlayer, fate.config().id, 0 );
          if( auto pNpc = fate.pEncounter->getBNpc( fate.config().startLayout ) )
            sendActorControlSelf( *pPlayer, id, UnregisterFateActor, pNpc->getId() );
        }
        // The collection timer already announced completion at the start of the grace period.
        if( started && !( success && inGracePeriod ) )
        {
          sendActorControl( *pPlayer, id, SetFateState, fate.config().id, static_cast< uint8_t >( fate.status ) );
        }
      }
      if( pPlayer->getFateId() != fate.config().id )
        continue;
      if( success && fate.isInitialized( id ) && fate.inRange( *pPlayer ) )
        fate.reward( *pPlayer, fate.participants.at( id ).credit );
      setParticipation( *pPlayer, 0, 0 );
    }
    fate.pEncounter->removeBNpcs( true );
  }

  void FateMgr::removeContext( Fate& fate, Entity::Player& player )
  {
    // Even a pending FATE_INIT_RETURN has a client context after CreateFate.
    if( fate.participants.erase( player.getId() ) )
      sendActorControlSelf( player, player.getId(), RemoveFate, fate.config().id );
  }

  void FateMgr::remove( Fate& fate )
  {
    for( const auto& [ id, pPlayer ] : m_territory.getPlayers() )
    {
      if( pPlayer->getFateId() == fate.config().id )
      {
        setParticipation( *pPlayer, 0, 0 );
      }
      const bool showResult = fate.isInitialized( id ) &&
                              ( fate.status == Common::FateStatus::Completed || fate.status == Common::FateStatus::Failed );
      if( showResult )
      {
        const auto result = fate.status == Common::FateStatus::Completed ? Common::FateStatus::ShowSuccess : Common::FateStatus::ShowFailure;
        sendActorControl( *pPlayer, id, SetFateState, fate.config().id, static_cast< uint8_t >( result ) );
      }
      removeContext( fate, *pPlayer );
      if( showResult )
      {
        sendActorControl( *pPlayer, id, SetFateState, fate.config().id, static_cast< uint8_t >( Common::FateStatus::Removed ) );
      }
    }
    if( !fate.objects.empty() )
      fate.clearCollection();
    Logger::info( "FATE {} ({}) removed at {}%", fate.config().id, fate.definition.name, fate.progress );
    fate.pEncounter.reset();
    fate.status = Common::FateStatus::Inactive;
    fate.participants.clear();
    fate.defeated.clear();
  }

  void FateMgr::clearPlayer( Entity::Player& player )
  {
    if( !m_directorPlayers.erase( player.getId() ) )
      return;

    setParticipation( player, 0, 0 );
    for( auto& [ id, fate ] : m_fates )
      removeContext( fate, player );

    // The 3.3 client's current FATE writes its timer to the director every frame.
    sendActorControlSelf( player, player.getId(), DirectorClear, Common::FATE_DIRECTOR_ID );
  }

  void FateMgr::leave( Entity::Player& player )
  {
    clearPlayer( player );
    if( m_territory.getPlayers().size() != 1 )
      return;

    for( auto& [ id, fate ] : m_fates )
      if( fate.pEncounter )
        remove( fate );
    m_nextRoll = 0;
  }
}// namespace Sapphire::World::Manager
