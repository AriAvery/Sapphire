
#include <Common.h>
#include <Logging/Logger.h>
#include <Util/Util.h>
#include <Util/UtilMath.h>
#include <Exd/ExdData.h>
#include <Network/CommonActorControl.h>
#include <Service.h>
#include "Event/Director.h"
#include "Event/EventDefs.h"
#include "Script/ScriptMgr.h"
#include "WorldServer.h"
#include "Manager/PlayerMgr.h"
#include "Manager/TerritoryMgr.h"
#include "Manager/EventMgr.h"
#include "Manager/WarpMgr.h"
#include "Network/Util/PacketUtil.h"
#include "Actor/Player.h"
#include "Actor/EventObject.h"

#include "Network/PacketWrappers/ActorControlPacket.h"
#include "Network/PacketWrappers/ActorControlSelfPacket.h"
#include "Network/PacketWrappers/EffectPacket1.h"

#include "Event/EventHandler.h"

#include "InstanceContent.h"
#include "DutyVictory.h"
#include "Dungeon.h"
#include "Manager/PartyMgr.h"
#include "ContentFinder/GuildhestRewards.h"
#include "xiv_offline/OfflineParty.h"
#include "xiv_offline/OfflineMode.h"
#include "xiv_offline/Palace.h"
#include "xiv_offline/PalaceItems.h"
#include "xiv_offline/PalaceNative.h"
#include "Network/PacketWrappers/UpdateContentPacket.h"
#include "Network/PacketWrappers/EventLogMessagePacket.h"
#include "Action/Resurrection.h"
#include "Action/Action.h"
#include "InstanceObjectCache.h"

#include <Encounter/Encounter.h>
#include <Task/MoveTerritoryTask.h>

#include "DatCategories/InstanceObjectParser.h"
#include <algorithm>
#include <cmath>


using namespace Sapphire::Common;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::Network::ActorControl;
using namespace Sapphire::World::Manager;

namespace Sapphire::World::Palace
{
  // 3.35 Deep Dungeon payloads. The client binds them to its active director.
  struct FloorMap : Network::Packets::FFXIVIpcBasePacket< 0x359 >
  {
    uint8_t layout, effects[3], special;
    std::array< uint8_t, 25 > rooms;
    uint8_t padding[2];
  };
  struct FloorInfo : Network::Packets::FFXIVIpcBasePacket< 0x35b >
  {
    uint8_t mode, floor, arm, armor, returnProgress, passageProgress;
    uint8_t items[4];
    uint8_t padding[6];
  };
  struct FloorParty : Network::Packets::FFXIVIpcBasePacket< 0x35c >
  {
    uint32_t ids[4];
    uint8_t rooms[4], padding[4];
  };
  static_assert( sizeof( FloorMap ) == 32 && sizeof( FloorInfo ) == 16 && sizeof( FloorParty ) == 24 );

  // Palace is solo. These caches belong to the bound player's director
  // and are invalidated on initialization, including a retry or re-entry.
  constexpr uint32_t MapSent = 6000190, InfoSent = 6000191, PartySent = 6000192;

  void syncNative( InstanceContent& instance, Entity::Player& player )
  {
    if( !player.isDirectorInitialized() || instance.getState() != DutyInProgress ) return;
    const auto number = instance.getCustomVar( FloorNumber );
    const auto route = instance.getCustomVar( Route );
    if( !number || number > LastFloor || route >= RouteCount ) return;
    auto& server = Common::Service< WorldServer >::ref();
    const auto seen = instance.getCustomVar( SeenRooms );
    const auto kills = instance.getCustomVar( Kills );
    if( kills > objectiveCount( number ) ) return;
    const auto mapState = number | ( route << 8 ) | ( seen << 16 );
    if( mapState != instance.getCustomVar( MapSent ) )
    {
      auto map = makeZonePacket< FloorMap >( player.getId() );
      auto& data = map->data();
      data = {};
      data.special = 0xff;
      data.rooms = nativeRooms( route, seen, number );
      server.queueForPlayer( player.getCharacterId(), map );
      instance.setCustomVar( MapSent, mapState );
    }
    const auto room = instance.getCustomVar( CurrentRoom );
    const auto partyState = number | ( room << 8 );
    if( room < std::size( MapCell ) && partyState != instance.getCustomVar( PartySent ) )
    {
      auto party = makeZonePacket< FloorParty >( player.getId() );
      auto& data = party->data();
      data = {};
      data.ids[0] = player.getId();
      data.rooms[0] = MapCell[ room ];
      for( size_t i = 1; i < std::size( data.ids ); ++i )
      {
        data.ids[i] = 0xe0000000;
        data.rooms[i] = 0xff;
      }
      server.queueForPlayer( player.getCharacterId(), party );
      instance.setCustomVar( PartySent, partyState );
    }
    const auto items = packedPomanders( instance );
    const auto arm = instance.getCustomVar( Arm );
    const auto armor = instance.getCustomVar( Armor );
    const auto progress = passageProgress( number, kills );
    const auto infoState = number | ( arm << 8 ) | ( armor << 16 ) | ( uint64_t( items ) << 24 ) |
                           ( uint64_t( progress ) << 56 );
    if( infoState != instance.getCustomVar( InfoSent ) )
    {
      auto info = makeZonePacket< FloorInfo >( player.getId() );
      auto& data = info->data();
      data = {};
      data.floor = nativeFloor( static_cast< uint32_t >( number ) );
      data.arm = static_cast< uint8_t >( arm );
      data.armor = static_cast< uint8_t >( armor );
      // The solo duty has no resurrection cairn.
      data.passageProgress = progress;
      for( uint32_t i = 0; i < 4; ++i )
        data.items[i] = static_cast< uint8_t >( items >> ( i * 8 ) );
      server.queueForPlayer( player.getCharacterId(), info );
      instance.setCustomVar( InfoSent, infoState );
    }
  }
}

// The instance script resolves hits against the positions locked at cast start.
void Sapphire::World::Palace::showBossAction( Entity::Player& player, uint32_t source, uint16_t action, bool casting,
                                               float x, float y, float z, float facing )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  if( !casting )
  {
    auto packet = makeEffectPacket1( source, player.getId(), action );
    packet->setRotation( Common::Util::floatToUInt16Rot( facing ) );
    server.queueForPlayer( player.getCharacterId(), packet );
    return;
  }
  auto packet = makeZonePacket< FFXIVIpcActorCast >( source );
  auto& data = packet->data();
  data.Action = data.ActionKey = action;
  data.ActionKind = 1;
  data.CastTime = 3.f;
  data.Target = action == 6419 ? player.getId() : source;
  data.Dir = facing;
  data.BallistaEntityId = Common::INVALID_GAME_OBJECT_ID;
  data.TargetPos[ 0 ] = Common::Util::floatToUInt16( x );
  data.TargetPos[ 1 ] = Common::Util::floatToUInt16( y );
  data.TargetPos[ 2 ] = Common::Util::floatToUInt16( z );
  server.queueForPlayer( player.getCharacterId(), packet );
}

// Visual packets for the solo floor. Damage is applied once by the instance script.
void Sapphire::World::Palace::showHazard( Entity::Player& player, uint32_t source, HazardEvent event )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  constexpr uint16_t Infatuation = 2619;
  if( event == HazardEvent::Casting )
  {
    auto packet = makeZonePacket< FFXIVIpcActorCast >( source );
    auto& data = packet->data();
    data.Action = data.ActionKey = Infatuation;
    data.ActionKind = 1;
    data.CastTime = 5.f;
    data.Target = player.getId();
    data.BallistaEntityId = Common::INVALID_GAME_OBJECT_ID;
    const auto pos = player.getPos();
    data.TargetPos[ 0 ] = Common::Util::floatToUInt16( pos.x );
    data.TargetPos[ 1 ] = Common::Util::floatToUInt16( pos.y );
    data.TargetPos[ 2 ] = Common::Util::floatToUInt16( pos.z );
    server.queueForPlayer( player.getCharacterId(), packet );
  }
  else if( event == HazardEvent::Interrupted )
    Network::Util::Packet::sendActorControl( player, source, ActorControlType::CastInterrupt, 0x219, 1, Infatuation, 1 );
  else if( event == HazardEvent::Mine || event == HazardEvent::Pox )
    server.queueForPlayer( player.getCharacterId(), makeEffectPacket1( source, player.getId(),
                           event == HazardEvent::Mine ? 2001 : Infatuation ) );
}

Sapphire::InstanceContent::InstanceContent( std::shared_ptr< Excel::ExcelStruct< Excel::InstanceContent > > pInstanceConfiguration,
                                            std::shared_ptr< Excel::ExcelStruct< Excel::ContentFinderCondition > > pContentFinderCondition,
                                            uint16_t territoryType,
                                            uint32_t guId,
                                            const std::string& internalName,
                                            const std::string& contentName,
                                            uint32_t instanceContentId ) :
  Territory( static_cast< uint16_t >( territoryType ), guId, internalName, contentName ),
  Director( Event::Director::InstanceContent, instanceContentId ),
  m_instanceConfiguration( pInstanceConfiguration ),
  m_contentFinderCondition( pContentFinderCondition ),
  m_instanceContentId( instanceContentId ),
  m_state( InstanceContentState::Created ),
  m_pEntranceEObj( nullptr ),
  m_instanceCommenceTime( 0 ),
  m_voteState( false ),
  m_currentBgm( pInstanceConfiguration->data().Music ),
  m_instanceExpireTime( Util::getTimeSeconds() + 300 ),
  m_instanceTerminateTime( 0 ),
  m_instanceResetTime( 0 ),
  m_instanceResetFinishTime( 0 ),
  m_instanceTerminate( false )
{

}

bool Sapphire::InstanceContent::init()
{
  if( !Territory::init() )
    return false;

  auto& scriptMgr = Common::Service< Scripting::ScriptMgr >::ref();
  scriptMgr.onInstanceInit( *this );

  return true;
}


Sapphire::InstanceContent::~InstanceContent()
{

}

uint32_t Sapphire::InstanceContent::getInstanceContentId() const
{
  return m_instanceContentId;
}

std::shared_ptr< Excel::ExcelStruct< Excel::InstanceContent > > Sapphire::InstanceContent::getInstanceConfiguration() const
{
  return m_instanceConfiguration;
}

void Sapphire::InstanceContent::onPlayerZoneIn( Entity::Player& player )
{
  Logger::debug( "InstanceContent::onPlayerZoneIn: Territory#{0}|{1}, Entity#{2}",
                 getGuId(), getTerritoryTypeId(), player.getId() );

  if( isTerminationReady() ) // wtf
  {
    Logger::warn( "Entity#{0} Appear for a terminated instance!", player.getId() );
    playerMgr().onExitInstance( player );
    return;
  }

  // The 3.3 Duty Finder keeps both flags set inside party duties, including solo entry.
  const bool palace = Common::isOfflineSession() && m_instanceContentId == 60001 && isPlayerBound( player.getId() );
  if( palace )
  {
    namespace P = World::Palace;
    const auto first = getCustomVar( P::SetStart );
    if( first && first <= P::LastFloor )
      setDirectorContent( P::setContentId( static_cast< uint32_t >( first ) ) );
    player.setConditions( { PlayerCondition::BoundByDuty, PlayerCondition::BoundByDuty48, PlayerCondition::DeepDungeon } );
  }
  else
    player.setConditions( { PlayerCondition::BoundByDuty, PlayerCondition::BoundByDuty48 } );
  // The offline course uses server scoring. A native Frontline director waits
  // for alliance setup for 45s. Palace needs the native director for its UI.
  if( palace || ( Common::isOfflineSession() && m_instanceContentId == 50001 && isPlayerBound( player.getId() ) ) )
  {
    m_spawnedPlayers.insert( player.getId() );
    if( m_instanceContentId == 50001 )
    {
      player.setDirectorInitialized( true );
      return;
    }
  }
  player.setDirectorId( getDirectorId() );
  player.setDirectorInitialized( false );
  sendDirectorInit( player );
}

void Sapphire::InstanceContent::onLeaveTerritory( Entity::Player& player )
{
  Logger::debug( "InstanceContent::onLeaveTerritory: Territory#{0}|{1}, Entity#{2}",
                 getGuId(), getTerritoryTypeId(), player.getId() );

  if( getInstanceContentId() == 13 )
    player.removeSingleStatusEffectById( 322 );
  // A wipe reloads the same territory. Keep the original reservation for that transfer.
  const bool resetting = m_state == InstanceContentState::DutyReset && player.getTerritoryId() == getGuId() &&
                         player.isConnected() && !m_exitingPlayers.count( player.getId() );
  uint8_t received = 0;
  if( !resetting )
  {
    if( auto member = m_boundPlayers.find( player.getId() ); member != m_boundPlayers.end() )
    {
      received = member->second.received;
    }
    if( auto gauge = getLimitBreak( player ) )
    {
      Common::Service< World::WorldServer >::ref().queueForPlayer( player.getCharacterId(),
          makeActorControlSelf( player.getId(), LimitBreakGauge, 0, 0 ) );
      if( gauge->caster == player.getId() )
      {
        if( auto cast = player.getCurrentAction(); cast && cast->getResultId() == gauge->result )
          cast->interrupt();
        gauge->caster = 0;
      }
      gauge->members.erase( player.getId() );
    }
    unbindPlayer( player.getId() );
    if( player.isConnected() )
    {
      World::OfflineParty::endDuty( player );
      Common::Service< World::WorldServer >::ref().queueForPlayer( player.getCharacterId(),
                                                                   makeUpdateContent( player.getId(), getTerritoryTypeId(), 5 ) );
    }
  }

  clearDirector( player );
  if( received && player.isConnected() )
  {
    auto& server = Common::Service< World::WorldServer >::ref();
    // Each commendation updates the total before its own notification.
    const auto previous = player.getCommendations() - received;
    for( uint8_t i = 0; i < received; ++i )
    {
      Network::Util::Packet::sendActorControlSelf( player, player.getId(), SetMvpPoint, previous + i + 1 );
      server.queueForPlayer( player.getCharacterId(), makeEventLogMessage( player.getId(), getDirectorId(), 926, {} ) );
    }
  }
  if( !resetting )
    Common::Service< World::WorldServer >::ref().instanceEvents().playerRemoved.publish( { *this, player } );
}

void Sapphire::InstanceContent::updateState( uint64_t tickCount )
{
  switch( m_state )
  {
    case InstanceContentState::Created:
    {
      if( !getInstancePlayerCount() )
        return;

      if( m_spawnedPlayers.size() != m_boundPlayers.size() )
      {
        return;
      }

      for( const auto& [ playerId, member ] : m_boundPlayers )
      {
        auto it = m_playerMap.find( playerId );
        if( it == m_playerMap.end() )
          return;

        auto pPlayer = it->second;
        if( !pPlayer->isLoadingComplete() ||
            !pPlayer->isDirectorInitialized() ||
            pPlayer->isInCutscene() ||
            ( Common::isOfflineSession() &&
              ( m_instanceContentId == 50001 || m_instanceContentId == 60001 ) &&
              pPlayer->hasCondition( PlayerCondition::BetweenAreas ) ) )
          return;
      }

      if( m_instanceCommenceTime == 0 )
      {
        m_instanceCommenceTime = tickCount + instanceStartDelay;
        return;
      }
      else if( tickCount < m_instanceCommenceTime )
        return;

      m_instanceCommenceTime = tickCount;
      uint32_t timeLimit = m_instanceConfiguration->data().Time;
      // Palace floor 1 has no configured duty time; use the 30 minute floor limit.
      if( Common::isOfflineSession() && m_instanceContentId == 60001 && !timeLimit )
        timeLimit = 30;
      setExpireValue( timeLimit * 60u );
      sendDutyCommence();

      if( m_pEntranceEObj )
        m_pEntranceEObj->setHidden( true );
      setState( InstanceContentState::DutyInProgress );

      break;
    }


    case InstanceContentState::DutyReset:
    {
      if( m_instanceResetTime == 0 )
      {
        sendDutyReset();
        m_instanceResetTime = tickCount + 3000;

        return;
      }
      else if( tickCount < m_instanceResetTime )
        return;

      if( m_instanceResetFinishTime == 0 )
      {
        m_instanceResetFinishTime = tickCount + 5000;

        for( auto& [ name, pEncounter ] : m_encounters )
        {
          if( pEncounter->getStatus() != World::Encounter::EncounterStatus::SUCCESS &&
              pEncounter->getStatus() != World::Encounter::EncounterStatus::UNINITIALIZED )
            pEncounter->reset();
        }

        if( m_pControllerEncounter )
          m_pControllerEncounter->reset();

        std::vector< Entity::PlayerPtr > playerList;

        auto& warpMgr = Common::Service< WarpMgr >::ref();
        auto& server = Common::Service< World::WorldServer >::ref();
        for( const auto& playerIt : m_playerMap )
        {
          auto pPlayer = playerIt.second;

          // Suspend companions until the return warp has completed.
          pPlayer->setCondition( Common::PlayerCondition::BetweenAreas );
          pPlayer->removeSingleStatusEffectById( World::Action::Resurrection::PendingRaise );
          // A local return needs the dead state until FINISH_LOADING so
          // WarpMgr can restore HP and send the revival flag with Appear.
          if( !Common::isOfflineSession() || pPlayer->getStatus() != Common::ActorStatus::Dead )
          {
            pPlayer->resetHp();
            pPlayer->resetMp();
            pPlayer->setStatus( Common::ActorStatus::Idle );
          }

          movePlayerToEntrance( *pPlayer );
          World::OfflineParty::resetDuty( *pPlayer );

          playerList.push_back( pPlayer );
        }

        for( const auto& pPlayer : playerList )
        {
          if( Common::isOfflineSession() )
          {
            // Return inside this duty. Re-entering the territory would clear
            // the director, replay coffer notifications and wait for a new init.
            if( pPlayer->isAlive() )
              Network::Util::Packet::sendHudParam( *pPlayer );
            warpMgr.requestWarp( *pPlayer, WarpType::WARP_TYPE_EXIT_RANGE, pPlayer->getPos(), pPlayer->getRot() );
          }
          else
            warpMgr.requestMoveTerritory( *pPlayer, WarpType::WARP_TYPE_INSTANCE_CONTENT, getGuId(), pPlayer->getPos(), pPlayer->getRot() );
        }

        if( m_pEntranceEObj )
          m_pEntranceEObj->setHidden( Common::isOfflineSession() );

        server.instanceEvents().reset.publish( { *this } );

        return;
      }
      else if( tickCount < m_instanceResetFinishTime )
        return;

      for( const auto& playerIt : m_playerMap )
      {
        auto pPlayer = playerIt.second;

        if( !pPlayer->isLoadingComplete() ||
            !pPlayer->isDirectorInitialized() ||
            pPlayer->isInCutscene() )
          return;
      }

      if( m_pEntranceEObj )
        m_pEntranceEObj->setHidden( true );
      sendForward();
      updateDutyClock( tickCount, true );

      setState( InstanceContentState::DutyInProgress );

      m_instanceResetTime = 0;
      m_instanceResetFinishTime = 0;
      break;
    }

    case InstanceContentState::DutyInProgress:
    {
      if( getExpireValue() == 0 &&
          !( Common::isOfflineSession() && m_instanceContentId == 50001 ) )
      {
        terminate( TerminateReason::TimeExpired );
        return;
      }
      updateDutyClock( tickCount );

      if( !getInstancePlayerCount() )
      {
        m_instanceTerminate = true;
        return;
      }

      if( Common::isOfflineSession() && m_instanceContentId == 50001 )
      {
        bool playerActive = false;
        for( const auto& [ id, member ] : m_boundPlayers )
        {
          auto it = m_playerMap.find( id );
          if( it == m_playerMap.end() || !it->second->isConnected() ||
              !it->second->isLoadingComplete() || !it->second->isAlive() ||
              m_exitingPlayers.count( id ) || ( m_frontline.playerId && m_frontline.playerId != id ) )
            continue;

          playerActive = true;
          auto player = it->second;

          if( !m_frontline.playerId )
          {
            Network::Util::Packet::sendChat( *player, Common::ChatType::SystemMessage,
              "Offline Secure: hold a point for 4s, then switch. From here A is 37y south, B 19y east and C 19y west. "
              "Capture 2/3/4 in 4 min for third/second/first." );
            m_frontline.playerId = id;
            setExpireValue( World::Frontline::Match::DURATION_MS / 1000 );
            updateDutyClock( tickCount );
          }

          const int previous = m_frontline.captures;
          m_frontline.update( tickCount, player->getPos().x, player->getPos().y, player->getPos().z );

          if( m_frontline.captures > previous && m_frontline.lastPoint >= 0 )
          {
            Network::Util::Packet::sendChat( *player, Common::ChatType::SystemMessage,
              "Captured " + std::string( World::Frontline::Match::NAMES[ m_frontline.lastPoint ] ) +
              " (" + std::to_string( m_frontline.captures ) + "). Move to another point!" );
          }
        }

        // Inactivity: no valid bound player -> terminate without clearing.
        if( !playerActive )
        {
          terminate( TerminateReason::TimeExpired );
          return;
        }

        if( m_frontline.done )
        {
          if( m_frontline.rank > 0 )
            setState( InstanceContentState::DutyFinished );
          else
            terminate( TerminateReason::TimeExpired );
          return;
        }
      }

      // Companions have no session in m_playerMap. Allow time for a Raise cast
      // and leave the choice to the player while a resurrection offer is active.
      bool wiped = m_exitingPlayers.empty();
      for( const auto& [ id, member ] : m_boundPlayers )
      {
        auto it = m_playerMap.find( id );
        if( it == m_playerMap.end() || !it->second->isLoadingComplete() || it->second->isAlive() ||
            it->second->hasStatusEffect( World::Action::Resurrection::PendingRaise ) )
        {
          wiped = false;
          break;
        }
      }
      if( !wiped )
        m_wipeDeadline = 0;
      else if( !m_wipeDeadline )
        m_wipeDeadline = tickCount + 12000;
      else if( tickCount >= m_wipeDeadline )
      {
        m_wipeDeadline = 0;
        setState( InstanceContentState::DutyReset );
        return;
      }

      updateBNpcs( tickCount );

      break;
    }


    case InstanceContentState::DutyFinished:
    {
      if( !getInstancePlayerCount() )
        m_instanceTerminate = true;

      if( !m_completionSent )
      {
        sendDutyComplete();

        for( auto& [ name, pEncounter ] : m_encounters )
          if( pEncounter )
            pEncounter->removeBNpcs();

        if( m_pControllerEncounter )
          m_pControllerEncounter->removeBNpcs();

        return;
      }

      // The loot window ends with a normal exit, never a failure scene.
      if( !getExpireValue() )
      {
        for( auto& [ id, player ] : m_playerMap )
          if( isPlayerBound( id ) && !m_exitingPlayers.count( id ) )
            playerMgr().onExitInstance( *player );
      }
      else
      {
        sendDutyVictoryMovie();
        updateDutyClock( tickCount );
      }
      break;
    }

    case InstanceContentState::Terminate:
    {
      if( tickCount >= m_instanceTerminateTime + 3000 )
      {
        for( const auto& [ playerId, member ] : m_boundPlayers )
        {
          if( auto it = m_playerMap.find( playerId ); it != m_playerMap.end() )
            playerMgr().onExitInstance( *it->second );
        }
      }
      if( !getInstancePlayerCount() )
        m_instanceTerminate = true;
      return;
    }
  }
}


Sapphire::World::Dungeon& Sapphire::InstanceContent::getDungeon()
{
  if( !m_pDungeon )
    m_pDungeon = std::make_unique< World::Dungeon >( *this );
  return *m_pDungeon;
}

Sapphire::World::PartyLimitBreak* Sapphire::InstanceContent::getLimitBreak( const Entity::Player& player )
{
  auto it = m_limitBreaks.find( player.getPartyId() );
  if( it == m_limitBreaks.end() || !it->second.members.count( player.getId() ) )
    return nullptr;
  return &it->second;
}

void Sapphire::InstanceContent::syncLimitBreak( const World::PartyLimitBreak& gauge, uint32_t buildType )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  for( const auto& [ id, player ] : m_playerMap )
    if( gauge.members.count( id ) )
      server.queueForPlayer( player->getCharacterId(), makeActorControlSelf( id, LimitBreakGauge, gauge.bars, gauge.amount, buildType ) );
}

void Sapphire::InstanceContent::sendLimitBreakCast( const World::PartyLimitBreak& gauge, uint32_t caster, uint32_t action, bool start )
{
  for( const auto& [ id, player ] : m_playerMap )
    if( gauge.members.count( id ) )
      for( auto member : gauge.members )
        Network::Util::Packet::sendActorControl( *player, member, start ? LimitbreakStart : LimitbreakPartyStart,
                                                 action, member == caster ? 0 : 1 );
}

void Sapphire::InstanceContent::updateLimitBreaks( uint64_t now )
{
  if( now < m_nextPartyCheck && m_state == DutyInProgress )
    return;
  m_nextPartyCheck = now + 250;
  const bool boss = m_state == DutyInProgress &&
                    ( ( m_pDungeon && m_pDungeon->finalEncounterActive() ) ||
                      ( m_pControllerEncounter && m_pControllerEncounter->getStatus() == World::Encounter::EncounterStatus::ACTIVE ) );
  std::set< uint64_t > parties;
  for( const auto& [ id, player ] : m_playerMap )
  {
    const auto partyId = player->getPartyId();
    if( !partyId || !parties.insert( partyId ).second )
      continue;
    auto party = Common::Service< World::Manager::PartyMgr >::ref().getParty( partyId );
    if( !party )
      continue;
    auto& gauge = m_limitBreaks[ partyId ];
    std::set< uint32_t > members;
    bool combat = false;
    for( auto memberId : party->MemberId )
    {
      const auto it = m_playerMap.find( memberId );
      auto member = it != m_playerMap.end() ? it->second : World::OfflineParty::find( memberId );
      if( !member || member->getPartyId() != partyId || member->getTerritoryId() != getGuId() )
        continue;
      members.insert( memberId );
      combat |= member->isInCombat();
    }
    // Close the party cast on a wipe or loss of the caster before replacing
    // the roster, while its original recipients can still be notified.
    if( gauge.caster )
    {
      auto caster = m_playerMap.find( gauge.caster );
      auto cast = caster != m_playerMap.end() ? caster->second->getCurrentAction() : nullptr;
      if( !cast || cast->getResultId() != gauge.result )
        gauge.caster = 0;
      else if( m_state != DutyInProgress || !members.count( gauge.caster ) || !caster->second->isAlive() ||
               members.size() < 4 || ( gauge.bars == 3 && members.size() < 8 ) || ( !boss && gauge.bars > ( members.size() >= 8 ? 2u : 1u ) ) )
        cast->interrupt();
    }
    const bool changed = members != gauge.members;
    gauge.members = std::move( members );
    if( gauge.update( now, combat && m_state == DutyInProgress, boss, m_state == DutyReset ) || changed )
      syncLimitBreak( gauge );
  }
  for( auto it = m_limitBreaks.begin(); it != m_limitBreaks.end(); )
    if( !parties.count( it->first ) )
      it = m_limitBreaks.erase( it );
    else
      ++it;
}

void Sapphire::InstanceContent::onUpdate( uint64_t tickCount )
{
  auto& scriptMgr = Common::Service< Scripting::ScriptMgr >::ref();

  // An abort has already queued the return warp. A local wipe warp would
  // cancel it. A disconnected solo player is unbound by logout instead.
  if( m_instanceContentId == 60001 && Common::isOfflineSession() &&
      ( !m_exitingPlayers.empty() || ( !m_playerMap.empty() && !m_playerMap.begin()->second->isConnected() ) ) )
    return;

  updateSpawnPoints();
  updateState( tickCount );
  if( m_state != InstanceContentState::Terminate && m_state != InstanceContentState::DutyReset )
    scriptMgr.onInstanceUpdate( *this, tickCount );
  if( m_instanceContentId == 60001 && Common::isOfflineSession() && m_state == DutyInProgress )
    for( const auto& [ id, player ] : m_playerMap )
      if( player && isPlayerBound( id ) && player->isConnected() && player->isLoadingComplete() &&
          !player->hasCondition( PlayerCondition::BetweenAreas ) )
        World::Palace::syncNative( *this, *player );
  if( m_pDungeon && ( m_state == InstanceContentState::DutyInProgress || m_state == InstanceContentState::DutyFinished ) )
    m_pDungeon->update( tickCount );
  else if( m_pDungeon && m_state != InstanceContentState::Terminate )
    m_pDungeon->updateLoot( tickCount );

  if( m_state == DutyInProgress || m_state == DutyFinished || m_state == DutyReset )
    updateLimitBreaks( tickCount );

  // A scripted victory can enable the exit immediately. Apply credit before the next player request.
  if( m_state == InstanceContentState::DutyFinished && !m_completionSent )
    updateState( tickCount );

}

void Sapphire::InstanceContent::onEventHandlerOrder( Entity::Player& player, uint32_t arg0, uint32_t arg1,
                                                     uint32_t arg2, uint32_t arg3, uint32_t arg4 )
{
  if( arg0 == getDirectorId() )
  {
    // The Deep Dungeon item grid sends the zero-based slot as an event order.
    if( arg1 == 0x10000001 && m_instanceContentId == 60001 && Common::isOfflineSession() )
    {
      namespace P = World::Palace;
      if( !isPlayerBound( player.getId() ) || player.getTerritoryId() != getGuId() ||
          !player.isDirectorInitialized() || getState() != DutyInProgress || !player.isConnected() ||
          !player.isLoadingComplete() || player.hasCondition( PlayerCondition::BetweenAreas ) )
        return;
      if( const auto name = P::pomanderCommand( arg2 ) )
      {
        const auto result = !player.isAlive() || player.isOccupiedByEvent() || player.getCurrentAction() ?
          std::string( "Wait until you are alive and finished casting." ) :
          P::usePomander( *this, name, Common::Util::getTimeMs() );
        Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage, result );
        setCustomVar( P::InfoSent, 0 );
        P::syncNative( *this, player );
      }
      return;
    }
    // Pulling Poison Posies and both level 25 guildhests send order zero after DutyComplete.
    // Leave is a separate AbortContent order. Do not replay credit or force an exit.
    if( !arg1 && !arg2 && !arg3 && !arg4 && m_completionSent && m_state == InstanceContentState::DutyFinished &&
        isPlayerBound( player.getId() ) &&
        ( m_instanceContentId == 10005 || m_instanceContentId == 10007 || m_instanceContentId == 10008 ) )
    {
      Logger::debug( "[{}] Guildhest {} post-completion order zero", player.getId(), m_instanceContentId );
      return;
    }
    switch( arg1 )
    {
      case EventHandlerOrderId::SheetDataReady:
      {
        break;
      }
      case EventHandlerOrderId::AbortContent:
      {
        switch( arg2 )
        {
          case 0: // Leave content
          case 1: // Force leave (AFK timer)
            playerMgr().onExitInstance( player );
            break;
        }
        break;
      }
      case 0x40000001: // 3.3 cutscene notification. Scene return advances the script.
      case EventHandlerOrderId::LuaOnStartCutscene:
      {
        Logger::debug( "[{}] Instance {:#x} cutscene order {:#x}, argument {}", player.getId(), arg0, arg1, arg2 );

        break;
      }
      case EventHandlerOrderId::VoteRequest:
      {
        Logger::debug( "[{0}] InstanceContent::onEventHandlerOrder: VoteRequest {1}.",
                       player.getId(), arg1 );
        break;
      }
      case EventHandlerOrderId::VoteReplay:
      {
        Logger::debug( "[{0}] InstanceContent::onEventHandlerOrder: VoteReplay {1} Accept {2}.",
                       player.getId(), arg1, arg2 );
        break;
      }
      default:
      {
        Logger::error( "[{0}] InstanceContent::onEventHandlerOrder: Unknown order {1:X}.",
                       player.getId(), arg1 );
        break;
      }
    }
  }
}

void Sapphire::InstanceContent::onInitDirector( Entity::Player& player )
{
  if( m_instanceContentId == 60001 && Common::isOfflineSession() )
  {
    setCustomVar( World::Palace::MapSent, 0 );
    setCustomVar( World::Palace::InfoSent, 0 );
    setCustomVar( World::Palace::PartySent, 0 );
  }
  sendDirectorVars( player );
  if( !player.isDirectorInitialized() && player.getDirectorId() == getDirectorId() )
  {
    Network::Util::Packet::sendActorControl( player.getInRangePlayerIds(), player.getId(), Network::ActorControl::SetContentId, getDirectorId() );
  }
  player.setDirectorInitialized( true );
}

void Sapphire::InstanceContent::onDirectorSync( Entity::Player& player )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  server.queueForPlayer( player.getCharacterId(), makeActorControlSelf( player.getId(), DirectorUpdate, 0x00110001, 0x80000000, 1 ) );
}

void Sapphire::InstanceContent::setVar( uint8_t index, uint8_t value )
{
  setDirectorVar( index, value );

  for( const auto& playerIt : m_playerMap )
  {
    if( playerIt.second->isDirectorInitialized() )
      sendDirectorVars( *playerIt.second );
  }

  Common::Service< World::WorldServer >::ref().instanceEvents().directorVarUpdated.publish( { *this, index, value } );
}

void Sapphire::InstanceContent::setSequence( uint8_t value )
{
  setDirectorSequence( value );

  for( const auto& playerIt : m_playerMap )
  {
    if( playerIt.second->isDirectorInitialized() )
      sendDirectorVars( *playerIt.second );
  }

  Common::Service< World::WorldServer >::ref().instanceEvents().directorSequenceUpdated.publish( { *this, value } );
}

void Sapphire::InstanceContent::setFlags( uint8_t value )
{
  setDirectorFlags( value );

  for( const auto& playerIt : m_playerMap )
  {
    if( playerIt.second->isDirectorInitialized() )
      sendDirectorVars( *playerIt.second );
  }

  Common::Service< World::WorldServer >::ref().instanceEvents().directorFlagsUpdated.publish( { *this, value } );
}

void Sapphire::InstanceContent::setCustomVar( uint32_t var, uint64_t value )
{
  Director::setCustomVar( var, value );

  Common::Service< World::WorldServer >::ref().instanceEvents().customVarUpdated.publish( { *this, var, value } );
}

void Sapphire::InstanceContent::startQte()
{
  auto& server = Common::Service< World::WorldServer >::ref();
  for( const auto& playerIt : m_playerMap )
  {
    auto player = playerIt.second;
    server.queueForPlayer( player->getCharacterId(), makeActorControlSelf( player->getId(), DirectorUpdate, getDirectorId(), 0x8000000A ) );
  }
}

void Sapphire::InstanceContent::startEventCutscene()
{
  auto& server = Common::Service< World::WorldServer >::ref();
  // TODO: lock player movement
  for( const auto& playerIt : m_playerMap )
  {
    auto player = playerIt.second;
    server.queueForPlayer( player->getCharacterId(), makeActorControlSelf( player->getId(), DirectorUpdate, getDirectorId(), 0x80000008 ) );
  }
}

void Sapphire::InstanceContent::endEventCutscene()
{
  auto& server = Common::Service< World::WorldServer >::ref();
  for( const auto& playerIt : m_playerMap )
  {
    auto player = playerIt.second;
    server.queueForPlayer( player->getCharacterId(), makeActorControlSelf( player->getId(), DirectorUpdate, getDirectorId(), 0x80000009 ) );
  }
}

void Sapphire::InstanceContent::onAddEObj( Entity::EventObjectPtr object )
{
  if( object->getName() == "Entrance" )
  {
    // Keep the scripted selection on shared maps, but don't let a later
    // unbound transition marker replace the actual barrier (Garuda EX).
    if( !m_pEntranceEObj || !m_pEntranceEObj->getBoundInstanceId() || object->getBoundInstanceId() )
    {
      m_pEntranceEObj = object;
      m_eventObjectMap[ object->getName() ] = object;
    }
  }
  else if( object->getName() != "none" )
    m_eventObjectMap[ object->getName() ] = object;

  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto objData = exdData.getRow< Excel::EObj >( object->getBaseId() );
  if( objData )
  {
    m_eventIdToObjectMap[ objData->data().EventHandler ] = object;
  }
  else
    Logger::error( "InstanceContent::onAddEObj Territory " +
                   m_internalName + ": No EObj data found for EObj with ID: " +
                   std::to_string( object->getBaseId() ) );
}

void Sapphire::InstanceContent::sendSharedGroup( uint32_t sharedGroupId, uint32_t timeIndex )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  for( const auto& playerIt : m_playerMap )
  {
    auto player = playerIt.second;
    server.queueForPlayer( player->getCharacterId(), makeActorControlSelf( player->getId(), DirectorUpdate, getDirectorId(),
                                                                              DirectorEventId::SetSharedGroupId, sharedGroupId, timeIndex ) );
  }
}

void Sapphire::InstanceContent::sendInvalidateTodoList()
{
  auto& server = Common::Service< World::WorldServer >::ref();
  for( const auto& playerIt : m_playerMap )
  {
    auto player = playerIt.second;
    server.queueForPlayer( player->getCharacterId(), makeActorControlSelf( player->getId(), DirectorUpdate, getDirectorId(),
                                                                              DirectorEventId::InvalidateTodoList ) );
  }
}

void Sapphire::InstanceContent::updateDutyClock( uint64_t now, bool restart )
{
  const auto remaining = getExpireValue();
  if( !remaining )
    return;
  // Availability changes are independent of ballots and their results.
  const auto elapsed = m_instanceCommenceTime && now > m_instanceCommenceTime ? now - m_instanceCommenceTime : 0;
  const uint8_t available = m_completionSent ? 0 : elapsed >= 900000 ? 2 : elapsed >= 300000 ? 1 : 0;
  const bool sync = restart || remaining <= m_nextTimerSync;
  if( !sync && available == m_dutyAvailability )
    return;
  for( const auto& [ id, player ] : m_playerMap )
  {
    if( !isPlayerBound( id ) || m_exitingPlayers.count( id ) )
      continue;
    for( uint8_t index = restart ? 0 : m_dutyAvailability; index < available; ++index )
      Network::Util::Packet::sendActorControlSelf( *player, id, DirectorUpdate, getDirectorId(), DutyAvailability, index, 1 );
    if( sync )
      Network::Util::Packet::sendActorControlSelf( *player, id, DirectorUpdate, getDirectorId(), SyncDutyTimer, remaining - 1 );
  }
  m_dutyAvailability = available;
  if( sync )
    m_nextTimerSync = ( remaining - 1 ) / 300 * 300;
}

void Sapphire::InstanceContent::sendCommendationChoices( Entity::Player& player )
{
  auto& voter = m_boundPlayers.at( player.getId() );
  if( voter.originalParty )
  {
    size_t count = 0;
    for( const auto& [ id, member ] : m_boundPlayers )
    {
      if( id == player.getId() || !member.originalParty || m_exitingPlayers.count( id ) ||
          ( *voter.originalParty && member.originalParty == voter.originalParty ) )
      {
        continue;
      }

      if( auto candidate = getPlayer( id ); candidate && candidate->isConnected() )
      {
        voter.choices[ count++ ] = candidate->getCharacterId();
        if( count == voter.choices.size() )
        {
          break;
        }
      }
    }
  }

  auto packet = makeZonePacket< FFXIVIpcMIPMemberList >( player.getId() );
  std::copy( voter.choices.begin(), voter.choices.end(), packet->data().ContentIds );
  Common::Service< World::WorldServer >::ref().queueForPlayer( player.getCharacterId(), packet );
}

void Sapphire::InstanceContent::submitCommendation( Entity::Player& player, uint64_t characterId )
{
  auto voter = m_boundPlayers.find( player.getId() );
  if( !characterId || voter == m_boundPlayers.end() || m_exitingPlayers.count( player.getId() ) )
  {
    return;
  }

  auto& choices = voter->second.choices;
  if( std::find( choices.begin(), choices.end(), characterId ) == choices.end() )
  {
    return;
  }

  // An offered player can leave before the selection arrives.
  for( auto& [ id, member ] : m_boundPlayers )
  {
    auto recipient = getPlayer( id );
    if( recipient && recipient->getCharacterId() == characterId && recipient->isConnected() && !m_exitingPlayers.count( id ) )
    {
      if( recipient->addCommendation() )
      {
        ++member.received;
        choices.fill( 0 );
      }
      return;
    }
  }
}

void Sapphire::InstanceContent::sendDutyComplete()
{
  if( m_completionSent || m_state != InstanceContentState::DutyFinished )
    return;

  m_completionSent = true;
  // Offline Secure and Palace floor 1 have no loot or native results window.
  const bool offlineShortExit = ( m_instanceContentId == 50001 || m_instanceContentId == 60001 ) &&
                                Common::isOfflineSession();
  const bool offlinePalaceFloorOne = m_instanceContentId == 60001 && Common::isOfflineSession();
  setExpireValue( offlineShortExit ? 10 : 600 );
  m_dutyAvailability = 0;
  m_nextTimerSync = offlineShortExit ? 10 : 300;
  auto& server = Common::Service< World::WorldServer >::ref();
  for( const auto& playerIt : m_playerMap )
  {
    auto player = playerIt.second;
    if( !isPlayerBound( player->getId() ) || m_exitingPlayers.count( player->getId() ) )
      continue;

    if( offlineShortExit && !offlinePalaceFloorOne && player->isConnected() && m_frontline.done &&
        m_frontline.playerId == player->getId() )
    {
      const auto amount = World::Frontline::Match::marks( m_frontline.rank );
      if( amount > 0 )
      {
        const auto earned = player->addEarnedCurrency( Common::CurrencyType::WolfMark, amount, 20000 );
        Network::Util::Packet::sendChat( *player, Common::ChatType::SystemMessage,
          "Offline Secure placement " + std::to_string( m_frontline.rank ) +
          ". Earned " + std::to_string( earned ) + " Wolf Marks. Leaving in 10 seconds." );
      }
    }

    const auto id = player->getId();
    server.queueForPlayer( player->getCharacterId(), makeUpdateContent( id, getTerritoryTypeId(), 4 ) );
    Network::Util::Packet::sendActorControlSelf( *player, id, DirectorUpdate, getDirectorId(), DutyComplete );
    auto& progress = player->getDutyProgress();
    // Palace floor 1 is a standalone offline floor: no clear progress or rewards.
    const bool firstClear = !offlinePalaceFloorOne && progress.complete( *player, m_instanceContentId );
    for( uint32_t index : { 0u, 1u } )
      Network::Util::Packet::sendActorControlSelf( *player, id, DirectorUpdate, getDirectorId(), DutyAvailability, index, 0 );
    sendCommendationChoices( *player );
    Network::Util::Packet::sendActorControlSelf( *player, id, DirectorUpdate, getDirectorId(), SyncDutyTimer,
                                                offlinePalaceFloorOne ? 9 : 599 );
    // The local client clears objectives on 03. It needs 02 separately
    // for the victory banner and the duty's ClearMusic.
    Network::Util::Packet::sendActorControlSelf( *player, id, DirectorUpdate, getDirectorId(), DutyClearPresentation,
                                               m_instanceConfiguration->data().ClearMusic );
    if( m_instanceContentId >= 10001 && m_instanceContentId <= 10014 && progress.isUnlocked( m_instanceContentId ) )
    {
      // GuildOrder stores the full first-time and repeat payouts. Generic
      // InstanceContent reward fields are empty for all fourteen ARR hests.
      auto order = Common::Service< Data::ExdData >::ref().getRow< Excel::GuildOrder >( m_instanceContentId - 10000 );
      if( !order )
        continue;
      const auto& reward = order->data().Reward;
      const size_t index = World::claimGuildhestBonus( *player, m_instanceContentId ) ? 0 : 1;
      playerMgr().onGainExp( *player, reward.Exp[ index ] );
      player->addCurrency( Common::CurrencyType::Gil, reward.Gil[ index ] );
    }
    else if( firstClear )
    {
      // TotalExp and TotalGil include the rest of the instance. Only pay the first-clear bonus here.
      const auto& reward = m_instanceConfiguration->data().Reward;
      if( reward.BeginnerBonusExp )
      {
        playerMgr().onGainExp( *player, reward.BeginnerBonusExp );
      }
      if( reward.BeginnerBonusGil )
        player->addCurrency( Common::CurrencyType::Gil, reward.BeginnerBonusGil );
      if( reward.BeginnerBonusExp || reward.BeginnerBonusGil )
        server.queueForPlayer( player->getCharacterId(), makeEventLogMessage( id, getDirectorId(), 2163,
                               { reward.BeginnerBonusExp, reward.BeginnerBonusGil } ) );
    }
  }
}

bool Sapphire::InstanceContent::canViewDutyMovie( Entity::Player& player ) const
{
  const auto id = player.getId();
  return isPlayerBound( id ) && !m_exitingPlayers.count( id ) && player.getTerritoryId() == getGuId() &&
         player.isLoadingComplete() && !player.hasCondition( Common::PlayerCondition::BetweenAreas ) &&
         !player.isOccupiedByEvent() && !player.getCurrentAction() && !player.getEventCount();
}

void Sapphire::InstanceContent::playDutyMovie( Entity::Player& player, uint32_t movie, uint32_t music, bool intro )
{
  auto& eventMgr = Common::Service< World::Manager::EventMgr >::ref();
  eventMgr.eventStart( player, player.getId(), getDirectorId(), Event::EventHandler::GameProgress, 1, 1 );
  eventMgr.playScene( player, getDirectorId(), 3, 0x08502403, { movie, 1, music, intro ? 1u : 0u } );
}

void Sapphire::InstanceContent::sendDutyVictoryMovie()
{
  // DutyComplete and the loot timer precede scene 3. Retry occupied viewers
  // on subsequent ticks without replaying the ending for the rest of the party.
  const auto movieId = World::dutyVictoryMovie( m_instanceContentId );
  if( !movieId )
    return;

  for( const auto& [ id, player ] : m_playerMap )
  {
    if( !player || m_dutyVictoryMovieViewers.count( id ) || !canViewDutyMovie( *player ) )
      continue;
    m_dutyVictoryMovieViewers.insert( id );
    playDutyMovie( *player, movieId, m_instanceConfiguration->data().ClearMusic, false );
  }
}

void Sapphire::InstanceContent::sendDutyCommence()
{
  auto& server = Common::Service< World::WorldServer >::ref();
  const auto remaining = getExpireValue();
  m_nextTimerSync = remaining ? ( remaining - 1 ) / 300 * 300 : 0;
  for( const auto& playerIt : m_playerMap )
  {
    auto player = playerIt.second;
    server.queueForPlayer( player->getCharacterId(), makeActorControlSelf( player->getId(), DirectorUpdate, getDirectorId(),
                                                                              DirectorEventId::DutyCommence, remaining ) );
    if( remaining )
      Network::Util::Packet::sendActorControlSelf( *player, player->getId(), DirectorUpdate, getDirectorId(), SyncDutyTimer, remaining - 1 );
  }
}

void Sapphire::InstanceContent::sendForward()
{
  auto& server = Common::Service< World::WorldServer >::ref();
  for( const auto& playerIt : m_playerMap )
  {
    auto player = playerIt.second;
    server.queueForPlayer( player->getCharacterId(), makeActorControlSelf( player->getId(), DirectorUpdate, getDirectorId(),
                                                                              DirectorEventId::Forward, getExpireValue() ) );
  }
}

void Sapphire::InstanceContent::sendDutyReset()
{
  auto& server = Common::Service< World::WorldServer >::ref();
  for( const auto& playerIt : m_playerMap )
  {
    auto player = playerIt.second;
    server.queueForPlayer( player->getCharacterId(), makeActorControlSelf( player->getId(), DirectorUpdate, getDirectorId(),
                                                                           DirectorEventId::LoadingScreen, 3000 ) );
  }
}

void Sapphire::InstanceContent::sendVoteState()
{
  auto& server = Common::Service< World::WorldServer >::ref();
  for( const auto& playerIt : m_playerMap )
  {
    auto player = playerIt.second;
    server.queueForPlayer( player->getCharacterId(), makeActorControlSelf( player->getId(), DirectorUpdate, getDirectorId(),
                                                                              DirectorEventId::VoteState, m_voteState ) );
  }
}

void Sapphire::InstanceContent::sendStringendoMode( uint16_t mode )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  for( const auto& playerIt : m_playerMap )
  {
    auto player = playerIt.second;
    server.queueForPlayer( player->getCharacterId(), makeActorControlSelf( player->getId(), DirectorUpdate, getDirectorId(),
                                                                              DirectorEventId::DutyComplete, mode ) );
  }
}

bool Sapphire::InstanceContent::hasPlayerPreviouslySpawned( Entity::Player& player ) const
{
  auto it = m_spawnedPlayers.find( player.getId() );
  return it != m_spawnedPlayers.end();
}

Sapphire::InstanceContentState Sapphire::InstanceContent::getState() const
{
  return m_state;
}

void Sapphire::InstanceContent::setState( InstanceContentState state )
{
  auto oldState = m_state;
  m_state = state;
  if( oldState != m_state )
    Common::Service< World::WorldServer >::ref().instanceEvents().stateChanged.publish( { *this, oldState, m_state } );
}

bool Sapphire::InstanceContent::StartCircle::contains( const Sapphire::Common::Vector3& pos ) const
{
  const float dx = pos.x - center.x;
  const float dz = pos.z - center.z;
  return dx * dx + dz * dz <= radius * radius;
}

std::optional< Sapphire::InstanceContent::StartCircle > Sapphire::InstanceContent::getStartCircle() const
{
  if( Common::isOfflineSession() && ( m_instanceContentId == 50001 || m_instanceContentId == 60001 ) )
    return std::nullopt;

  if( !m_pEntranceEObj )
    return std::nullopt;

  const auto boundId = m_pEntranceEObj->getBoundInstanceId();
  if( !boundId )
    return std::nullopt;

  auto& instanceObjectCache = Common::Service< InstanceObjectCache >::ref();
  auto group = instanceObjectCache.getSharedGroup( getTerritoryTypeId(), boundId );
  if( !group )
    return std::nullopt;

  const auto& transform = group->header.Transformation;
  const auto& center = transform.Translation;
  // The octagonal walls are centered 3y (6y for the alliance ring) from
  // the origin. Allow for their thickness and the actor's footprint.
  const float inset = group->AssetPath.find( "sgvf_w_lvd_b0286.sgb" ) != std::string::npos ? 5.4f : 2.4f;
  const float radius = inset * std::min( std::abs( transform.Scale.x ), std::abs( transform.Scale.z ) );
  if( !std::isfinite( center.x ) || !std::isfinite( center.y ) || !std::isfinite( center.z ) ||
      !std::isfinite( radius ) || radius <= 0.f )
    return std::nullopt;

  return StartCircle{ { center.x, center.y, center.z }, radius };
}

std::pair< Sapphire::Common::Vector3, float > Sapphire::InstanceContent::getEntrancePosition() const
{
  if( Common::isOfflineSession() && m_instanceContentId == 50001 )
    return { { 0.f, -15.f, -200.f }, 0.f };
  if( Common::isOfflineSession() && m_instanceContentId == 60001 )
  {
    const auto& entry = World::Palace::Rooms[ 0 ];
    return { { entry.x, entry.y, entry.z }, 0.f };
  }
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto& instanceObjectCache = Common::Service< InstanceObjectCache >::ref();
  auto contentInfo = exdData.getRow< Excel::InstanceContent >( m_instanceContentId );
  auto rect = instanceObjectCache.getEventRange( contentInfo->data().EntranceRect );

  Common::Vector3 pos{};
  float rot = PI / 2;
  if( rect )
  {
    const auto& transform = rect->header.Transformation;
    pos = { transform.Translation.x, transform.Translation.y, transform.Translation.z };
    rot = Util::eulerToDirection( { transform.Rotation.x, transform.Rotation.y, transform.Rotation.z } );
  }
  const auto rectPos = pos;
  if( const auto circle = getStartCircle() )
    pos = circle->center;
  else if( m_pEntranceEObj )
    pos = m_pEntranceEObj->getPos();
  else
    return { pos, rot };

  if( auto direction = instanceObjectCache.getEntranceDirection( getTerritoryTypeId(), pos ) )
    return { pos, *direction };

  std::optional< Common::Vector3 > goal;
  if( m_pControllerEncounter )
    goal = m_pControllerEncounter->getArenaCenter();
  else if( m_pDungeon )
    goal = m_pDungeon->entranceGoal();

  // Trials and guildhests usually have no EntranceRect. Face the opening
  // arena, including arenas offset from the world origin.
  if( !rect && !goal )
  {
    auto exit = m_eventObjectMap.find( "Exit" );
    if( exit != m_eventObjectMap.end() && Common::Util::distance( pos, exit->second->getPos() ) <= 60.f )
      goal = exit->second->getPos();
  }
  if( goal && m_pNaviProvider && m_pNaviProvider->hasNaviMesh() &&
      ( rect || Common::Util::distance( pos, *goal ) > 40.f ) )
  {
    // The first objective can be several turns away. Look down the first
    // stretch of the corridor, past the starting barrier.
    const auto path = m_pNaviProvider->findFollowPath( pos, *goal );
    auto ahead = std::find_if( path.begin(), path.end(), [&]( const auto& point ) {
      return std::hypot( point.x - pos.x, point.z - pos.z ) >= 10.f;
    } );
    if( ahead != path.end() )
      goal = *ahead;
    else if( rect )
      goal.reset();
  }
  if( rect && !goal )
  {
    // For blocked corridors a nearby intro trigger marks the approach
    // from behind. Ignore distant triggers on shared maps.
    const auto offset = pos - rectPos;
    const auto distance = std::hypot( offset.x, offset.z );
    if( distance >= 4.f && distance <= 32.f )
      goal = pos + offset;
  }
  if( goal )
  {
    const auto delta = *goal - pos;
    const auto distance = std::hypot( delta.x, delta.z );
    // Preserve authored directions already pointing along the approach.
    if( distance > 0.1f && ( !rect || std::sin( rot ) * delta.x + std::cos( rot ) * delta.z < 0.85f * distance ) )
      rot = std::atan2( delta.x, delta.z );
  }
  return { pos, rot };
}

void Sapphire::InstanceContent::movePlayerToEntrance( Sapphire::Entity::Player& player )
{
  auto [ pos, rot ] = getEntrancePosition();
  if( m_pDungeon && m_pDungeon->getCheckpoint() )
    pos = *m_pDungeon->getCheckpoint();
  player.setRot( rot );
  player.setPos( pos );
}

void Sapphire::InstanceContent::onBeforePlayerZoneIn( Sapphire::Entity::Player& player )
{
  // remove any players from the instance who aren't bound on zone in
  if( !isPlayerBound( player.getId() ) )
    playerMgr().onExitInstance( player );

  // if a player has already spawned once inside this instance, don't move them if they happen to zone in again
  if( !hasPlayerPreviouslySpawned( player ) )
  {
    movePlayerToEntrance( player );
  }

  player.resetObjSpawnIndex();
}

Sapphire::Entity::EventObjectPtr Sapphire::InstanceContent::getEObjByName( const std::string& name )
{
  auto it = m_eventObjectMap.find( name );
  if( it == m_eventObjectMap.end() )
    return nullptr;

  return it->second;
}

Sapphire::Entity::EventObjectPtr Sapphire::InstanceContent::getEObjByBaseId( uint32_t baseId )
{
  for( auto& eobj : m_eventObjectMap )
    if( eobj.second->getBaseId() == baseId )
      return eobj.second;

  return nullptr;
}


Sapphire::Entity::EventObjectPtr Sapphire::InstanceContent::getEObjById( uint32_t eobjId )
{
  for( auto& eobj : m_eventIdToObjectMap )
    if( eobj.second->getId() == eobjId )
      return eobj.second;

  return nullptr;
}

void Sapphire::InstanceContent::onTalk( Sapphire::Entity::Player& player, uint32_t eventId, uint64_t actorId )
{
  if( getInstanceContentId() == 60001 && Common::isOfflineSession() )
  {
    namespace P = World::Palace;
    for( uint32_t i = 0; i < P::CofferCount; ++i )
    {
      auto chest = getEObjByName( P::cofferName( i ) );
      if( !chest || chest->getId() != static_cast< uint32_t >( actorId ) )
        continue;
      // The talk handler itself has already occupied the player.
      if( player.isOccupiedByEvent() && ( player.getEventCount() != 1 || !player.getEvent( eventId ) ) )
        return;
      if( getState() == DutyInProgress && isPlayerBound( player.getId() ) && player.isConnected() &&
          player.isLoadingComplete() && player.isAlive() && !player.getCurrentAction() &&
          !player.hasCondition( Common::PlayerCondition::BetweenAreas ) )
        Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage, P::openCoffer( *this, player.getPos(), i ) );
      return;
    }
  }

  // todo: handle exit (and maybe shortcut?) behaviour here

  /*auto it = m_eventIdToObjectMap.find( eventId );
  if( it == m_eventIdToObjectMap.end() )
    return;

  if( auto onTalk = it->second->getOnTalkHandler() )
    onTalk( player, it->second, getAsInstanceContent(), actorId );
  else
    PlayerMgr::sendDebug( player, "No onTalk handler found for interactable eobj with EObjID#{0}, eventId#{1}",
                          it->second->getObjectId(), eventId );*/
                        
  auto& scriptMgr = Common::Service< Scripting::ScriptMgr >::ref();
  scriptMgr.onTalk( player, actorId, eventId );
}

void
Sapphire::InstanceContent::onEnterTerritory( Entity::Player& player, uint32_t eventId, uint16_t param1, uint16_t param2 )
{
  auto& scriptMgr = Common::Service< Scripting::ScriptMgr >::ref();
  auto& eventMgr = Common::Service< World::Manager::EventMgr >::ref();
  scriptMgr.onInstanceEnterTerritory( *this, player, eventId, param1, param2 );
  if( m_pDungeon )
  {
    m_pDungeon->sendCoffers( player );
    m_pDungeon->sendLootRights( player );
  }

  if( !hasPlayerPreviouslySpawned( player ) )
  {
    m_spawnedPlayers.insert( player.getId() );
    eventMgr.playScene( player, getDirectorId(), DirectorSceneId::SetupEventArgsOnStart, NO_DEFAULT_CAMERA | CONDITION_CUTSCENE |
                        HIDE_HOTBAR | SILENT_ENTER_TERRI_BGM | SILENT_ENTER_TERRI_SE | SILENT_ENTER_TERRI_ENV |
                        DISABLE_STEALTH | 0x00100000 | LOCK_HUD | LOCK_HOTBAR | DISABLE_CANCEL_EMOTE,
                        getEntrySceneParams( false ) );
  }
  else
  {
    eventMgr.playScene( player, getDirectorId(), DirectorSceneId::SetupEventArgsInProgress, NO_DEFAULT_CAMERA | HIDE_HOTBAR,
                        getEntrySceneParams( true ) );
  }
}

std::vector< uint32_t > Sapphire::InstanceContent::getEntrySceneParams( bool inProgress )
{
  // 3.3 scene 1 has seven arguments. A zero music override leaves the
  // territory's own BGM in control. Scene 2 appends the remaining time.
  std::vector< uint32_t > params{ getCurrentBGM(), 0, 14400, 0, 0, 0, getOptionFlags() };
  if( inProgress )
    params.push_back( getExpireValue() );
  return params;
}

void Sapphire::InstanceContent::setCurrentBGM( uint16_t bgmIndex )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  m_currentBgm = bgmIndex;

  for( const auto& playerIt : m_playerMap )
  {
    auto player = playerIt.second;
    server.queueForPlayer( player->getCharacterId(),
      makeActorControlSelf( player->getId(), DirectorUpdate, getDirectorId(),
                                                 DirectorEventId::BGM, bgmIndex ) );
  }
}

void Sapphire::InstanceContent::setPlayerBGM( Sapphire::Entity::Player& player, uint16_t bgmId )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  server.queueForPlayer( player.getCharacterId(), makeActorControlSelf( player.getId(), DirectorUpdate, getDirectorId(),
                                                                        DirectorEventId::BGM, bgmId ) );
}

uint16_t Sapphire::InstanceContent::getCurrentBGM() const
{
  return m_currentBgm;
}

void Sapphire::InstanceContent::setVoteState( bool state )
{
  m_voteState = state;
  sendVoteState();
}

bool Sapphire::InstanceContent::getVoteState() const
{
  return m_voteState;
}

bool Sapphire::InstanceContent::bindPlayer( uint32_t playerId, uint8_t partySize, std::optional< uint64_t > originalParty )
{
  if( !playerId || !partySize || m_instanceTerminate || isPlayerBound( playerId ) ||
      m_state == InstanceContentState::DutyFinished || m_state == InstanceContentState::Terminate )
    return false;

  if( !m_contentMemberType )
    m_contentMemberType = Common::Service< Data::ExdData >::ref().getRow< Excel::ContentMemberType >( m_contentFinderCondition->data().ContentMemberType );
  if( !m_contentMemberType )
    return false;

  size_t occupied = partySize;
  for( const auto& [ id, member ] : m_boundPlayers )
  {
    occupied += member.partySize;
  }
  if( occupied > m_contentMemberType->data().PartyMemberCount )
    return false;

  // Companions reserve places but have no client to acknowledge director initialization.
  m_boundPlayers.emplace( playerId, DutyMember{ partySize, originalParty } );
  return true;
}

bool Sapphire::InstanceContent::requestExit( uint32_t playerId )
{
  if( !m_exitingPlayers.insert( playerId ).second )
    return false;
  // Block !palace move during the delay before the exit transfer executes.
  if( m_instanceContentId == 60001 && Common::isOfflineSession() )
    if( auto player = getPlayer( playerId ) )
      player->setCondition( PlayerCondition::BetweenAreas );
  return true;
}

bool Sapphire::InstanceContent::isPlayerBound( uint32_t playerId ) const
{
  return m_boundPlayers.count( playerId ) > 0;
}

void Sapphire::InstanceContent::unbindPlayer( uint32_t playerId )
{
  m_exitingPlayers.erase( playerId );
  m_boundPlayers.erase( playerId );
  m_spawnedPlayers.erase( playerId );
  if( m_boundPlayers.empty() )
    m_instanceTerminate = true;
}

void Sapphire::InstanceContent::clearDirector( Entity::Player& player )
{
  sendDirectorClear( player );

  if( player.getDirectorId() == getDirectorId() )
  {
    Network::Util::Packet::sendActorControl( player.getInRangePlayerIds(), player.getId(), Network::ActorControl::SetContentId, 0 );
    player.setDirectorId( 0 );
  }
  player.setDirectorInitialized( false );
  player.removeCondition( PlayerCondition::BoundByDuty );
  player.removeCondition( PlayerCondition::BoundByDuty48 );
  if( m_instanceContentId == 60001 && Common::isOfflineSession() )
    player.removeCondition( PlayerCondition::DeepDungeon );
}

uint32_t Sapphire::InstanceContent::getExpireValue()
{
  auto timeNow = Util::getTimeSeconds();
  return m_instanceExpireTime > timeNow ? m_instanceExpireTime - timeNow : 0;
}

uint32_t Sapphire::InstanceContent::getOptionFlags()
{
  uint32_t bitFlag = 0;

  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto contentInfo = exdData.getRow< Excel::ContentMemberType >( m_contentFinderCondition->data().ContentMemberType );

  if( contentInfo && contentInfo->data().PartyMemberCount == 1 )
    bitFlag |= 1;

  if( getVoteState() )
    bitFlag |= 4;

  bitFlag |= 0x80;

  return bitFlag;
}

void Sapphire::InstanceContent::terminate( uint8_t reason )
{
  if( reason == TerminateReason::TimeExpired || reason == TerminateReason::TimeLimitReached )
    sendDutyFailed( true );
  else
    sendDutyFailed( false );

  m_instanceTerminateTime = Util::getTimeMs();
  setState( InstanceContentState::Terminate );
}

void Sapphire::InstanceContent::clearEncounters()
{
  m_pControllerEncounter.reset();
  m_encounters.clear();
}

bool Sapphire::InstanceContent::isTerminationReady() const
{
  return m_instanceTerminate && m_boundPlayers.empty();
}

void Sapphire::InstanceContent::sendDutyFailed( bool force )
{
  auto& eventMgr = Common::Service< World::Manager::EventMgr >::ref();

  for( const auto& playerIt : m_playerMap )
  {
    auto player = playerIt.second;
    eventMgr.eventStart( *player, player->getId(), getDirectorId(), Event::EventHandler::EventType::GameProgress, 0, 0 );
    eventMgr.playScene( *player, getDirectorId(), DirectorSceneId::DutyFailed,
                        NO_DEFAULT_CAMERA | CONDITION_CUTSCENE |
                        HIDE_HOTBAR | SILENT_ENTER_TERRI_BGM | SILENT_ENTER_TERRI_SE | SILENT_ENTER_TERRI_ENV |
                        DISABLE_STEALTH | 0x00100000 | LOCK_HUD | LOCK_HOTBAR | DISABLE_CANCEL_EMOTE,
                        { 1 }, nullptr );
  }
}

void Sapphire::InstanceContent::setExpireValue( uint32_t value )
{
  m_instanceExpireTime = Util::getTimeSeconds() + value;
  m_nextTimerSync = value;
}

size_t Sapphire::InstanceContent::getInstancePlayerCount() const
{
  return m_boundPlayers.size();
}

std::set< uint32_t > Sapphire::InstanceContent::getSpawnedPlayerIds() const
{
  return m_spawnedPlayers;
}

void Sapphire::InstanceContent::setControllerEncounter( World::Encounter::EncounterPtr pEncounter )
{
  m_pControllerEncounter = pEncounter;
}

Sapphire::World::Encounter::EncounterPtr Sapphire::InstanceContent::getControllerEncounter()
{
  return m_pControllerEncounter;
}
