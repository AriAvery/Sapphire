#include <Common.h>
#include <Vector3.h>
#include <Network/CommonNetwork.h>
#include <Network/GamePacket.h>
#include <Network/CommonActorControl.h>
#include <Logging/Logger.h>
#include <Network/PacketContainer.h>
#include <Network/PacketDef/Chat/ServerChatDef.h>
#include <Util/Util.h>

#include <unordered_map>
#include <cmath>
#include <Network/PacketDef/Zone/ClientZoneDef.h>
#include <Service.h>

#include "Network/GameConnection.h"

#include "Territory/Territory.h"
#include "Territory/InstanceContent.h"
#include "Territory/InstanceObjectCache.h"


#include "Network/PacketWrappers/PlayerSetupPacket.h"
#include "Network/PacketWrappers/UpdateFindContentPacket.h"
#include "Network/PacketWrappers/UpdateContentPacket.h"
#include "Network/PacketWrappers/RetainerListPacket.h"
#include "Network/PacketWrappers/OfflineServicePackets.h"
#include "Network/PacketWrappers/CompanyProfilePacket.h"
#include "xiv_offline/Wishlist.h"
#include <Exd/ExdData.h>
#include "xiv_offline/OfflineMode.h"
#include "xiv_offline/Palace.h"
#include "xiv_offline/PalaceProgress.h"
#include "xiv_offline/PalaceItems.h"
#include <Actor/EventObject.h>
#include "ContentFinder/ContentFinder.h"
#include "xiv_offline/Cactpot.h"
#include "Network/PacketWrappers/PingPacket.h"
#include "Network/PacketWrappers/MoveActorPacket.h"
#include "Network/PacketWrappers/ChatPacket.h"
#include "Network/PacketWrappers/ActorControlPacket.h"
#include "Network/PacketWrappers/ActorControlSelfPacket.h"
#include "Network/PacketWrappers/ActorControlTargetPacket.h"
#include "Network/PacketWrappers/GearSetPackets.h"
#include "Network/Util/PacketUtil.h"

#include "Manager/DebugCommandMgr.h"
#include "Manager/MarketMgr.h"
#include "Manager/TerritoryMgr.h"
#include "Manager/ChatChannelMgr.h"
#include "Manager/PlayerMgr.h"
#include "Manager/WarpMgr.h"
#include "Manager/ItemMgr.h"
#include "Manager/MgrUtil.h"

#include "Action/Action.h"

#include "Session.h"
#include "WorldServer.h"
#include "xiv_offline/OfflineParty.h"
#include "xiv_offline/Workshop.h"
#include "Quest/BattleLeve.h"
#include "Manager/FreeCompanyMgr.h"
#include <ForwardsCommon.h>
#include "DatCategories/InstanceObjectParser.h"

using namespace Sapphire::Common;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::Network::Packets::WorldPackets::Client;
using namespace Sapphire::Network::Packets::WorldPackets;
using namespace Sapphire::Network::ActorControl;
using namespace Sapphire::World::Manager;

namespace Sapphire::World::Frontline
{
  bool handleCommand( Entity::Player& player, const std::string& command )
  {
    if( !Common::isOfflineSession() || command != "!frontline" )
      return false;
    Common::Service< ContentFinder >::ref().registerContentRequest( player, 376, 0 );
    return true;
  }
}

namespace Sapphire::World::Palace
{
  void advanceToEntrance( Entity::Player& player )
  {
    const auto& start = Rooms[ 0 ];
    player.setCondition( PlayerCondition::BetweenAreas );
    Common::Service< WarpMgr >::ref().requestWarp( player, WarpType::WARP_TYPE_EXIT_RANGE,
                                                   { start.x, start.y, start.z }, 0.f );
  }

  bool handleCommand( Entity::Player& player, const std::string& command )
  {
    const bool set = command == "!palace set";
    const bool use = command == "!palace use" || command.rfind( "!palace use ", 0 ) == 0;
    if( !Common::isOfflineSession() ||
        ( command != "!palace" && command != "!palace leave" && command != "!palace move" &&
          command != "!palace open" && !use && !set ) )
      return false;

    auto tell = [ &player ]( const std::string& reason )
    {
      Network::Util::Packet::sendChat( player, ChatType::SystemMessage, reason );
      return true;
    };

    auto& mgr = Common::Service< TerritoryMgr >::ref();
    auto zone = mgr.getTerritoryByGuId( player.getTerritoryId() );
    auto floor = zone ? zone->getAsInstanceContent() : nullptr;
    if( floor && floor->getInstanceContentId() == 60001 && floor->isPlayerBound( player.getId() ) )
    {
      if( !player.isConnected() || !player.isLoadingComplete() || player.hasCondition( PlayerCondition::BetweenAreas ) ||
          floor->getState() == InstanceContentState::DutyReset )
        return tell( "Please wait for the transfer to finish." );
      if( command == "!palace leave" )
      {
        Common::Service< PlayerMgr >::ref().onExitInstance( player );
        return true;
      }
      if( floor->getState() != InstanceContentState::DutyInProgress )
        return tell( "The floor is not in progress." );
      const auto route = floor->getCustomVar( Route );
      const auto kills = floor->getCustomVar( Kills );
      if( route >= RouteCount || kills > GuardCount || !floor->getEObjByName( "PalaceFloorOne_Passage" ) )
        return tell( "The floor is unavailable. Use !palace leave to return." );
      if( use || command == "!palace open" )
      {
        if( !player.isAlive() || player.isOccupiedByEvent() || player.getCurrentAction() )
          return tell( "Wait until you are alive and finished casting." );
        if( use )
          return tell( usePomander( *floor, command.size() > 12 ? command.substr( 12 ) : "",
                                    Common::Util::getTimeMs() ) );
        return tell( openCoffer( *floor, player.getPos() ) );
      }
      if( command == "!palace move" )
      {
        if( !player.isAlive() || player.isInCombat() || player.isOccupiedByEvent() || player.getCurrentAction() ||
            floor->getCustomVar( BronzePending ) )
          return tell( "Wait until you are alive, idle and out of combat." );
        const auto& landing = Landings[ Routes[ route ][ kills + 1 ] ];
        const auto& goal = target( route, kills );
        player.setCondition( PlayerCondition::BetweenAreas );
        Common::Service< WarpMgr >::ref().requestWarp( player, WarpType::WARP_TYPE_EXIT_RANGE,
          { landing.x, landing.y, landing.z }, std::atan2( goal.x - landing.x, goal.z - landing.z ) );
        return true;
      }
      const auto pos = player.getPos();
      return tell( objective( route, kills, pos.x, pos.z, floor->getCustomVar( FloorNumber ) ) );
    }
    if( command != "!palace" && !set )
      return tell( "You are not in the Palace." );
    // updatePrevTerritory records a safe return point only in these territory types.
    if( !zone || floor || ( !mgr.isDefaultTerritory( player.getTerritoryTypeId() ) &&
                            !mgr.isHousingTerritory( player.getTerritoryTypeId() ) ) ||
        !player.isConnected() || !player.isLoadingComplete() || !player.isAlive() || player.isInCombat() ||
        player.isOccupiedByEvent() || player.getOnlineStatus() == OnlineStatus::Busy ||
        player.hasCondition( PlayerCondition::BetweenAreas ) || player.hasCondition( PlayerCondition::BoundByDuty ) ||
        player.hasCondition( PlayerCondition::WaitingForDutyFinder ) ||
        Common::Service< ContentFinder >::ref().isQueued( player ) ||
        player.hasCondition( PlayerCondition::Mounted ) || player.getCurrentMount() != 0 || player.getPartyId() != 0 ||
        player.getRole() == Role::None || player.getRole() == Role::Gatherer || player.getRole() == Role::Crafter )
      return tell( "You cannot enter a duty right now." );

    Ranks saved;
    if( set && !loadRanks( progressDirectory(), player.getCharacterId(), saved ) )
      return tell( "Cannot read your Palace checkpoint. No progress has been changed." );
    if( set && saved.checkpoint == LastFloor )
      return tell( "All prototype sets cleared. Use !palace for standalone Floor 1." );
    auto pZone = mgr.createInstanceContent( 174 );
    auto pInstance = pZone ? pZone->getAsInstanceContent() : nullptr;
    if( !pInstance || pInstance->getInstanceContentId() != 60001 || pInstance->getTerritoryTypeId() != 561 ||
        !pInstance->getEObjByName( "PalaceFloorOne_Passage" ) || !pInstance->bindPlayer( player.getId(), 1 ) )
    {
      if( pInstance )
        mgr.removeTerritoryInstance( pInstance->getGuId() );
      return tell( "The duty could not be created." );
    }

    auto& server = Common::Service< WorldServer >::ref();
    auto& warpMgr = Common::Service< WarpMgr >::ref();
    if( set )
      pInstance->setCustomVar( SetStart, saved.checkpoint + 1 );
    const auto [ pos, rot ] = pInstance->getEntrancePosition();
    player.setCondition( PlayerCondition::BetweenAreas );
    server.queueForPlayer( player.getCharacterId(), makeUpdateFindContent( player.getId(), 561, SetResultReadyToEnter, 1 ) );
    server.queueForPlayer( player.getCharacterId(), makeUpdateContent( player.getId(), 561, 0 ) );
    warpMgr.requestMoveTerritory( player, WarpType::WARP_TYPE_INSTANCE_CONTENT, pInstance->getGuId(), pos, rot );
    return true;
  }
}


void Sapphire::Network::GameConnection::setProfileHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcSetSearchInfo >( inPacket );

  player.setOnlineStatusCustomMask( packet.data().OnlineStatus );
  const auto status = player.getOnlineStatusCustomMask() | player.getOnlineStatusMask();
  const auto selectRegion = packet.data().Region;

  player.setSearchInfo( selectRegion, 0, packet.data().SearchComment );

  if( player.isNewAdventurer() && !( status & ( static_cast< uint64_t >( 1 ) << static_cast< uint8_t >( OnlineStatus::NewAdventurer ) ) ) )
    // mark player as not new adventurer anymore
    player.setNewAdventurer( false );
  else if( status & ( static_cast< uint64_t >( 1 ) << static_cast< uint8_t >( OnlineStatus::NewAdventurer ) ) )
    // mark player as new adventurer
    player.setNewAdventurer( true );

  auto statusPacket = makeZonePacket< FFXIVIpcSetOnlineStatus >( player.getId() );
  statusPacket->data().onlineStatusFlags = status;
  queueOutPacket( statusPacket );

  auto searchInfoPacket = makeZonePacket< WorldPackets::Server::FFXIVIpcSetProfileResult >( player.getId() );
  searchInfoPacket->data().OnlineStatus = status;
  searchInfoPacket->data().Region = player.getSearchSelectRegion();
  searchInfoPacket->data().SelectClassID = packet.data().SelectClassID;
  searchInfoPacket->data().CurrentSelectClassID = packet.data().CurrentSelectClassID;
  strcpy( searchInfoPacket->data().SearchComment, player.getSearchMessage() );
  queueOutPacket( searchInfoPacket );

  Network::Util::Packet::sendActorControl( player.getInRangePlayerIds( true ), player.getId(), SetStatusIcon, static_cast< uint8_t >( player.getOnlineStatus() ) );
}

void Sapphire::Network::GameConnection::getProfileHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  auto searchInfoPacket = makeZonePacket< FFXIVIpcGetProfileResult >( player.getId() );
  searchInfoPacket->data().OnlineStatus = player.getOnlineStatusMask() | player.getOnlineStatusCustomMask();
  searchInfoPacket->data().Region = player.getSearchSelectRegion();
  strcpy( searchInfoPacket->data().SearchComment, player.getSearchMessage() );
  queueOutPacket( searchInfoPacket );
}

void Sapphire::Network::GameConnection::getSearchCommentHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  auto targetId = *reinterpret_cast< const uint32_t* >( &inPacket.data[ 0x10 ] );
  auto pPlayer = playerMgr().getPlayer( targetId );

  Logger::debug( "getSearchCommentHandler: {0}", targetId );

  if( !pPlayer || pPlayer->isActingAsGm() || pPlayer->getTerritoryTypeId() != player.getTerritoryTypeId() )
    return;

  // retail sends the requester's id as both (isForSelf)
  auto searchInfoPacket = makeZonePacket< FFXIVIpcGetSearchCommentResult >( player.getId() );
  searchInfoPacket->data().TargetEntityID = targetId;
  strcpy( searchInfoPacket->data().SearchComment, pPlayer->getSearchMessage() );
  server().queueForPlayer( player.getCharacterId(), searchInfoPacket );

}

void Sapphire::Network::GameConnection::reqExamineFcInfo( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  auto targetId = *reinterpret_cast< const uint32_t* >( &inPacket.data[ 0x18 ] );
  server().queueForPlayer( player.getCharacterId(), makeCompanyProfile( player, targetId, 0 ) );
}

void Sapphire::Network::GameConnection::joinChatChannelHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto joinChannelPacket = ZoneChannelPacket< Client::FFXIVIpcJoinChatChannel >( inPacket );
  const uint64_t channelIdReq = joinChannelPacket.data().ChannelID;

  auto& chatChannelMgr = Common::Service< ChatChannelMgr >::ref();

  if( !chatChannelMgr.isChannelValid( joinChannelPacket.data().ChannelID ) )
    return Logger::warn( "Failed to join chat channel - Invalid chat channel specified!" );

  chatChannelMgr.addToChannel( joinChannelPacket.data().ChannelID, player );

  auto chatChannelResultPacket = makeZonePacket< FFXIVIpcChatChannelResult >( player.getId() );
  chatChannelResultPacket->data().ChannelID = channelIdReq;
  chatChannelResultPacket->data().TargetCharacterID = player.getId();
  chatChannelResultPacket->data().CommunityID = player.getCharacterId();
  chatChannelResultPacket->data().UpPacketNo = 0; // todo: define behavior
  chatChannelResultPacket->data().Result = 0; // todo: define behavior
  queueOutPacket( chatChannelResultPacket );

  auto joinChannelResultPacket = makeChatPacket< Packets::Server::FFXIVJoinChannelResult >( player.getId() );
  joinChannelResultPacket->data().channelID = channelIdReq;
  joinChannelResultPacket->data().characterID = player.getId();
  joinChannelResultPacket->data().result = 0;
  queueOutPacket( joinChannelResultPacket );
}


void Sapphire::Network::GameConnection::moveHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  if( player.hasCondition( Common::PlayerCondition::BetweenAreas ) )
    return;
  using MoveData = Client::FFXIVIpcUpdatePosition;
  using InstanceMove = Client::FFXIVIpcUpdatePositionInstance;
  static_assert( sizeof( MoveData ) == 24 && sizeof( InstanceMove ) == 40 );
  if( inPacket.data.size() < sizeof( FFXIVARR_IPC_HEADER ) )
    return;
  const auto length = inPacket.data.size() - sizeof( FFXIVARR_IPC_HEADER );
  MoveData data{};
  FFXIVARR_IPC_HEADER header{};
  std::memcpy( &header, inPacket.data.data(), sizeof( header ) );
  if( header.type == Client::MovePvP )
  {
    if( length != sizeof( InstanceMove ) )
      return;
    const auto packet = ZoneChannelPacket< InstanceMove >( inPacket );
    const auto& instance = packet.data();
    // Both formats share the movement pipeline. Never advance to the prediction.
    data.dir = instance.dir;
    data.dirBeforeSlip = instance.dirBeforeSlip;
    data.pos = instance.pos;
    data.flag = instance.flag;
    data.flag2 = instance.flag2;
    data.flag_unshared = instance.flag_unshared;
  }
  else
  {
    if( header.type != Client::Move || length != sizeof( MoveData ) )
      return;
    data = ZoneChannelPacket< MoveData >( inPacket ).data();
  }
  if( !std::isfinite( data.dir ) || !std::isfinite( data.pos.x ) ||
      !std::isfinite( data.pos.y ) || !std::isfinite( data.pos.z ) )
    return;

  bool bPosChanged = true;
  if( data.pos.x == player.getPos().x && data.pos.y == player.getPos().y && data.pos.z == player.getPos().z )
    bPosChanged = false;

  // The client may have sent a movement update before receiving Fetters.
  // Keep the prisoner at the gaol until the encounter releases them.
  if( player.hasStatusEffect( 292 ) )
  {
    if( bPosChanged )
      player.setPos( player.getPos(), false, true );
    return;
  }

  // An intro can end on one client while the rest of the party is loading.
  if( bPosChanged && player.hasCondition( Common::PlayerCondition::BoundByDuty ) )
  {
    auto zone = Common::Service< TerritoryMgr >::ref().getTerritoryByGuId( player.getTerritoryId() );
    auto duty = zone ? zone->getAsInstanceContent() : nullptr;
    if( duty && duty->getState() == InstanceContentState::Created )
    {
      auto circle = duty->getStartCircle();
      if( circle && !circle->contains( { data.pos.x, data.pos.y, data.pos.z } ) )
      {
        player.setPos( circle->contains( player.getPos() ) ? player.getPos() : circle->center, false, true );
        return;
      }
    }
  }

  player.setRot( data.dir );
  player.setPos( { data.pos.x, data.pos.y, data.pos.z } );

  if( player.getCurrentAction() && bPosChanged && player.getCurrentAction()->getCastTimeRest() > 500 )
    player.getCurrentAction()->setInterrupted( Common::ActionInterruptType::RegularInterrupt );

  auto clientAnimationType = data.flag;
  auto animationState = data.flag;
  auto animationType = data.flag2;
  auto animColType = data.flag2;
  auto headRotation = data.flag_unshared;
  uint8_t orgAnimationType = animationType;
  uint8_t unknownRotation = 0;
  uint16_t animationSpeed = MoveSpeed::Walk;

  animationType |= clientAnimationType;

  if( animationType & Strafing )
  {
    if( animationType & Walking )
      headRotation = 0xFF;
    else if( headRotation < 0x7F )
      headRotation += 0x7F;
    else if( headRotation > 0x7F )
      headRotation -= 0x7F;
  }
  if( animationType == Running )
  {
    headRotation = 0x7F;
    animationSpeed = MoveSpeed::Run;
  }
  if( animationType & Jumping )
  {

    if( animColType == MoveState::LeaveCollision )
    {
      if( orgAnimationType & clientAnimationType )
        animationType += 0x10;
      else
        animationType += 0x04;
    }

    if( animColType == MoveState::LeaveCollision || animColType == MoveState::StartFalling )
    {
      player.setFalling( true, { data.pos.x, data.pos.y, data.pos.z } );
    }
  }

  if( animationSpeed == MoveSpeed::Run )
    player.setRunning( true );
  else if( animationSpeed == MoveSpeed::Walk )
    player.setRunning( false );

  if( animColType == MoveState::EnterCollision )
  {
    animationType = 2;
    player.setFalling( false, { data.pos.x, data.pos.y, data.pos.z } );
  }

  if( player.isFalling() )
  {
    animationType += 0x10;
    unknownRotation = 0x7F;
  }

  uint64_t currentTime = Common::Util::getTimeMs();

  player.m_lastMoveTime = currentTime;
  player.m_lastMoveflag = animationType;

  // if no one is in range, don't bother trying to send a position update
  if( !player.hasInRangeActor() )
    return;

  // todo: probably move this into a builder and send the packet on Player::update if( m_dirtyFlags & DirtyFlag::Position )
  //auto movePacket = std::make_shared< MoveActorPacket >( player, headRotation, animationType, animationState, animationSpeed, unknownRotation );
  auto movePacket = std::make_shared< MoveActorPacket >( player, headRotation, data.flag, data.flag2, animationSpeed, unknownRotation );
  server().queueForPlayers( player.getInRangePlayerIds(), movePacket );
}

void Sapphire::Network::GameConnection::configHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcConfig >( inPacket );

  player.setConfigFlags( packet.data().flag );

}

void Sapphire::Network::GameConnection::zoneJumpHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcZoneJump >( inPacket );
  auto& data = packet.data();
  const auto exitBoxId = data.ExitBox;

  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto& instanceObjectCache = Common::Service< InstanceObjectCache >::ref();

  auto pTeri = teriMgr.getTerritoryByGuId( player.getTerritoryId() );
  auto tInfo = pTeri->getTerritoryTypeInfo();

  auto pExitRange = instanceObjectCache.getExitRange( player.getTerritoryTypeId(), exitBoxId );

  Common::Vector3 targetPos{};
  Common::Vector3 targetRot{};
  uint32_t targetZone{128};
  float rotation = 0.0f;

  if( pExitRange )
  {
    auto pPopRange = instanceObjectCache.getPopRangeInfo( pExitRange->header.destInstanceObjectId );
    if( pPopRange )
    {
      targetZone = pExitRange->header.destTerritoryType;
      targetPos = pPopRange->m_pos;
      rotation = pPopRange->m_rotation;
      PlayerMgr::sendDebug( player, "ZoneLine #{0} found. Rotation: {1}, Zone: #{2} ", exitBoxId, rotation, targetZone );
    }
  }

  PlayerMgr::sendDebug( player, "Walking ZoneLine#{0}", exitBoxId );
  auto pTargetTeri = teriMgr.getTerritoryByTypeId( targetZone );
  if( !pTargetTeri )
    return;

  auto& warpMgr = Common::Service< WarpMgr >::ref();
  warpMgr.requestMoveTerritory( player, Common::WARP_TYPE_NORMAL_POS, pTargetTeri->getGuId(), targetPos, rotation );

}


void Sapphire::Network::GameConnection::newDiscoveryHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto& instanceObjectCache = Common::Service< InstanceObjectCache >::ref();
  auto pTeri = teriMgr.getTerritoryByGuId( player.getTerritoryId() );
  if( !pTeri )
    return;
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcNewDiscovery >( inPacket );
  const auto layoutId = packet.data().LayoutId;

  auto pRefInfo = instanceObjectCache.getMapRange( player.getTerritoryTypeId(), layoutId );

  PlayerMgr::sendDebug( player, "Discovery ref pos id#{0}", layoutId );

  if( !pRefInfo || !pRefInfo->header.discoveryEnabled )
    return;

  // Multi-floor duties share discovery bits but acknowledge the actual floor.
  const auto& range = pRefInfo->header;
  const auto mapId = range.mapEnabled && range.mapId ? range.mapId : pTeri->getTerritoryTypeInfo()->data().Map;
  auto discoveryPacket = makeZonePacket< FFXIVIpcDiscoveryReply >( player.getId() );
  discoveryPacket->data().mapId = mapId;
  discoveryPacket->data().mapPartId = range.discoveryIndex;
  server().queueForPlayer( player.getCharacterId(), discoveryPacket );
  playerMgr().onDiscoverArea( player, mapId, range.discoveryIndex );

}

void Sapphire::Network::GameConnection::loginHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcLoginHandler >( inPacket );
  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  player.setIsLogin( true );
  player.setConnected( true );
  if( !teriMgr.joinWorld( player ) )
  {
    player.setIsLogin( false );
    player.setConnected( false );
    player.setMarkedForRemoval();
    disconnect();
    return;
  }

  m_pSession->notifyLogin();
}

void Sapphire::Network::GameConnection::syncHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcPingHandler >( inPacket );
  auto& data = packet.data();

  queueOutPacket( std::make_shared< WorldPackets::Server::PingPacket >( player, data.clientTimeValue ) );

  auto pSession = server().getSession( player.getCharacterId() );
  if( !pSession )
    return;

  pSession->setLastPing( Common::Util::getTimeSeconds() );
}

void Sapphire::Network::GameConnection::setLanguageHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{

  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pCurrentZone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );
  if( !pCurrentZone )
  {
    Logger::error( "Invalid territory for player {}", player.getId() );
    return; 
  }
  
  pCurrentZone->onFinishLoading( player );

  // Enable actor visibility now. FINISH_LOADING releases BetweenAreas.
  player.setLoadingComplete( true );

  // if this is a login event
  if( player.isLogin() )
    playerMgr().sendLoginMessage( player );

  // spawn the player for himself
  player.spawn( player.getAsPlayer() );
  Network::Util::Packet::sendCondition( player );

  // notify the zone of a change in position to force an "inRangeActor" update
  pCurrentZone->updateActorPosition( player );
}

void Sapphire::Network::GameConnection::pcSearchHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcPcSearch >( inPacket );
  auto& data = packet.data();

  // TODO: implement player search
  auto& server = Common::Service< World::WorldServer >::ref();

  bool isLastName = data.CharacterName[ 0 ] == ' ';

  std::string queryName = data.CharacterName;
  if( !isLastName )
    queryName += " ";

  // on lastName, client automatically adds a space to first character - no need to manually add space

  auto queryPlayers = playerMgr().searchPlayersByName( queryName );

  // store result in player - we don't map out query keys to data yet
  std::vector< uint32_t > entityIdVec;

  for( const auto& pPlayer : queryPlayers )
  {
    if( !pPlayer || !pPlayer->isConnected() )
      continue;

    entityIdVec.emplace_back( pPlayer->getId() );
  }

  player.setLastPcSearchResult( entityIdVec );

  // send amount of results found - client requires this to "enable" displaying new queries

  auto pcSearchResultPacket = makeZonePacket< FFXIVIpcPcSearchResult >( player.getId() );
  pcSearchResultPacket->data().ResultCount = static_cast< int16_t >( entityIdVec.size() );

  queueOutPacket( pcSearchResultPacket );
}

void Sapphire::Network::GameConnection::chatHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  auto& debugCommandMgr = Common::Service< DebugCommandMgr >::ref();
  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();

  const auto packet = ZoneChannelPacket< Client::FFXIVIpcChatHandler >( inPacket );
  auto& data = packet.data();

  auto pCurrentZone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );

  if( data.message[ 0 ] == '!' )
  {
    std::string command( data.message, strnlen( data.message, sizeof( data.message ) ) );
    if( Common::Service< World::Manager::FreeCompanyMgr >::ref().command( player, command ) ||
      World::BattleLeve::handleCommand( player, command ) || World::Workshop::handleCommand( player, command ) ||
      World::Frontline::handleCommand( player, command ) ||
      World::Palace::handleCommand( player, command ) ||
      World::Cactpot::handleCommand( player, command ) ||
        World::OfflineParty::handleCommand( player, command ) )
      return;

    // execute game console command
    debugCommandMgr.execCommand( command.data() + 1, player );
    return;
  }

  auto chatType = packet.data().chatType;

  //ToDo, need to implement sending GM chat types.
  auto chatPacket = std::make_shared< WorldPackets::Server::ChatPacket >( player, chatType, data.message );

  switch( chatType )
  {
    case ChatType::Say:
    {
      if( player.isActingAsGm() )
        chatPacket->data().type = static_cast< uint16_t >( ChatType::GMSay );

      pCurrentZone->queuePacketForRange( player, 50.f, chatPacket );
      break;
    }
    case ChatType::Yell:
    {
      if( player.isActingAsGm() )
        chatPacket->data().type = static_cast< uint16_t >( ChatType::GMYell );

      pCurrentZone->queuePacketForRange( player, 6000.f, chatPacket );
      break;
    }
    case ChatType::Shout:
    {
      if( player.isActingAsGm() )
        chatPacket->data().type = static_cast< uint16_t >( ChatType::GMShout );

      pCurrentZone->queuePacketForRange( player, 6000.f, chatPacket );
      break;
    }
    default:
    {
      pCurrentZone->queuePacketForRange( player, 50.f, chatPacket );
      break;
    }
  }

}

// TODO: this handler needs to be improved for timed logout, also the session should be instantly removed
// currently we wait for the session to just time out after logout, this can be a problem is the user tries to
// log right back in.
// Also the packet needs to be converted to an ipc structure
void Sapphire::Network::GameConnection::logoutHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  auto logoutPacket = makeZonePacket< FFXIVIpcEnableLogout >( player.getId() );
  logoutPacket->data().content = 0x02;
//  logoutPacket->data().flags2 = 0x2000;
  queueOutPacket( logoutPacket );

  player.setMarkedForRemoval();
}


void Sapphire::Network::GameConnection::tellHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcChatTo >( inPacket );
  auto& data = packet.data();

  auto& server = Common::Service< World::WorldServer >::ref();


  auto pTargetPlayer = playerMgr().getPlayer( data.toName );

  if( !pTargetPlayer || !pTargetPlayer->isConnected() )
  {
    auto tellErrPacket = makeZonePacket< Packets::Server::FFXIVIpcTellNotFound >( player.getId() );
    strcpy( tellErrPacket->data().toName, data.toName );
    sendSinglePacket( tellErrPacket );
    return;
  }

  if( pTargetPlayer->hasCondition( PlayerCondition::BetweenAreas ) )
  {
    // send error for player between areas
    // TODO: implement me
    return;
  }

  if( pTargetPlayer->hasCondition( PlayerCondition::BoundByDuty ) && !player.isActingAsGm() )
  {
    auto boundPacket = makeChatPacket< Packets::Server::FFXIVRecvFinderStatus >( player.getId() );
    strcpy( boundPacket->data().toName, data.toName );
    server.queueChatForPlayer( player.getCharacterId(), boundPacket );
    return;
  }

  if( pTargetPlayer->getOnlineStatus() == OnlineStatus::Busy && !player.isActingAsGm() )
  {
    auto busyPacket = makeChatPacket< Packets::Server::FFXIVRecvBusyStatus >( player.getId() );
    strcpy( busyPacket->data().toName, data.toName );
    server.queueChatForPlayer( player.getCharacterId(), busyPacket );
    return;
  }

  auto tellPacket = makeChatPacket< Packets::Server::FFXIVChatFrom >( player.getId() );
  strcpy( tellPacket->data().message, data.message );
  strcpy( tellPacket->data().fromName, player.getName().c_str() );
  tellPacket->data().fromCharacterID = player.getCharacterId();

  if( player.isActingAsGm() )
  {
    tellPacket->data().type |= ChatFromType::GmTellMsg; //TODO: Is there an enum for this? or is it only GM?
  }
  server.queueChatForPlayer( pTargetPlayer->getCharacterId(), tellPacket );
}

void Sapphire::Network::GameConnection::chatToChannelHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ChatChannelPacket< Client::FFXIVIpcChatToChannel >( inPacket );
  auto& data = packet.data();

  auto& chatChannelMgr = Common::Service< ChatChannelMgr >::ref();

  std::string message( data.message, strnlen( data.message, sizeof( data.message ) ) );
  if( Common::Service< World::Manager::FreeCompanyMgr >::ref().command( player, message ) ||
      World::BattleLeve::handleCommand( player, message ) || World::Workshop::handleCommand( player, message ) ||
      World::Frontline::handleCommand( player, message ) ||
      World::Palace::handleCommand( player, message ) ||
      World::Cactpot::handleCommand( player, message ) ||
      World::OfflineParty::handleCommand( player, message ) )
    return;

  chatChannelMgr.sendMessageToChannel( data.channelID, player, message );
}

void Sapphire::Network::GameConnection::catalogSearch( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  auto& marketMgr = Common::Service< MarketMgr >::ref();

  const auto packet = ZoneChannelPacket< Client::FFXIVIpcCatalogSearch >( inPacket );
  const auto& data = packet.data();

  marketMgr.searchMarketboard(
    player,
    data.SearchCategory,
    data.MaxLevel,
    data.ClassJob,
    data.ItemName,
    data.RequestKey,
    data.NextIndex
  );
}

// Also used for recommended gear
void Sapphire::Network::GameConnection::gearSetEquip( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  if( inPacket.data.size() < sizeof( FFXIVARR_IPC_HEADER ) + sizeof( Client::FFXIVIpcGearSetEquip ) )
    return;

  const auto packet = ZoneChannelPacket< Client::FFXIVIpcGearSetEquip >( inPacket );
  const auto& set = packet.data();
  if( player.applyGearSet( set.contextId, set.storageId, set.containerIndex ) )
    return;

  Network::Util::Packet::sendChat( player, Common::ChatType::SystemMessage,
                                   "Unable to equip gear set. Check the items and available inventory space." );
  GearSetPackets rejected( player, {} );
  server().queueForPlayer( player.getCharacterId(), rejected.batch );
  player.sendGearInventory();
}

void Sapphire::Network::GameConnection::getRetainerList( const Packets::FFXIVARR_PACKET_RAW&, Entity::Player& player )
{
  if( Sapphire::Common::isOfflineSession() )
    server().queueForPlayer( player.getCharacterId(), makeEmptyRetainerList( player.getId() ) );
}

void Sapphire::Network::GameConnection::marketBoardRequestItemInfo( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcMarketBoardRequestItemListingInfo >( inPacket );

  auto& marketMgr = Common::Service< MarketMgr >::ref();

  marketMgr.requestItemListingInfo( player, packet.data().catalogId, packet.data().requestId );
}

void Sapphire::Network::GameConnection::marketBoardRequestItemListings( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< Client::FFXIVIpcMarketBoardRequestItemListings >( inPacket );

  auto& marketMgr = Common::Service< MarketMgr >::ref();

  marketMgr.requestItemListings( player, packet.data().itemCatalogId );
}


void Sapphire::Network::GameConnection::wishlistHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  FFXIVARR_IPC_HEADER header{};
  if( !Common::isOfflineSession() || !player.getCharacterId() || inPacket.data.size() != sizeof( header ) + 8 )
    return;
  std::memcpy( &header, inPacket.data.data(), sizeof( header ) );
  const auto* body = inPacket.data.data() + sizeof( header );
  World::Wishlist list( "../../../local/" + std::to_string( player.getCharacterId() ) + ".wishlist" );
  if( header.type == Client::GetRequestItemList )
  {
    server().queueForPlayer( player.getCharacterId(), makeWishlistPage( player.getId(), body[ 0 ], list.items() ) );
    return;
  }

  const bool add = header.type == Client::AddRequestItem;
  if( !add && header.type != Client::RemoveRequestItem )
    return;
  uint32_t id;
  std::memcpy( &id, body, sizeof( id ) );
  const auto item = Common::Service< Data::ExdData >::ref().getRow< Excel::Item >( id );
  const bool allowed = !add || ( item && item->data().SearchCategory && !item->data().DisablePassedOthers );
  const bool saved = allowed && list.change( id, add );
  server().queueForPlayer( player.getCharacterId(), makeWishlistResult( player.getId(), id, add, saved ) );
}

void Sapphire::Network::GameConnection::getLetterMessageHandler( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  if( !Common::isOfflineSession() || inPacket.data.size() != sizeof( FFXIVARR_IPC_HEADER ) + 8 )
    return;
  const auto* body = inPacket.data.data() + sizeof( FFXIVARR_IPC_HEADER );
  server().queueForPlayer( player.getCharacterId(), makeEmptyLetterPage( player.getId(), body[ 0 ], body[ 1 ] ) );
}
