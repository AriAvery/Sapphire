#include <Service.h>

#include "TaskMgr.h"
#include "WarpMgr.h"
#include <Quest/BattleLeve.h>
#include "TerritoryMgr.h"

#include <WorldServer.h>
#include <Logging/Logger.h>
#include <Exd/ExdData.h>

#include "Task/MoveTerritoryTask.h"
#include "Task/WarpTask.h"

#include <Network/CommonActorControl.h>
#include <Network/PacketWrappers/ActorControlSelfPacket.h>
#include <Network/PacketWrappers/WarpPacket.h>
#include <Network/PacketWrappers/ActorControlPacket.h>
#include <Network/Util/PacketUtil.h>

#include <Manager/PlayerMgr.h>
#include <Manager/MgrUtil.h>

#include "Actor/Player.h"
#include <Territory/InstanceObjectCache.h>
#include <Territory/InstanceContent.h>
#include <Territory/Territory.h>

using namespace Sapphire::World::Manager;
using namespace Sapphire::World;
using namespace Sapphire;
using namespace Sapphire::Common;
using namespace Sapphire::Network::ActorControl;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

namespace
{
  void sendWarpStart( Entity::Player& player, WarpType type, uint16_t territory, WarpEffect effect )
  {
    auto& server = Common::Service< WorldServer >::ref();
    auto start = makeWarpStart( player.getId(), type, territory, false, effect );
    server.queueForPlayer( player.getCharacterId(), start );
    server.queueForPlayers( player.getInRangePlayerIds(), makeWarpDeparture( player.getId(), start->data(), territory, false ) );
  }

  void sendAethernetDeparture( Entity::Player& player )
  {
    Common::Service< WorldServer >::ref().queueForPlayer( player.getCharacterId(),
      makeAethernetDeparture( player.getId() ) );
    if( !player.getGmInvis() )
    {
      constexpr uint32_t warpStart = 140; // ActionTimeline warp/warp_start
      Network::Util::Packet::sendActorControl( player.getInRangePlayerIds(), player.getId(), PlayCharacterActionTimeline, warpStart );
    }
  }
}

void WarpMgr::requestMoveTerritory( Entity::Player& player, Common::WarpType warpType,
                                    uint32_t targetTerritoryId, Common::Vector3 targetPos, float targetRot, Common::WarpEffect effect )
{
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();

  auto pTeri = teriMgr.getTerritoryByGuId( targetTerritoryId );
  if( !pTeri )
  {
    Logger::error( "Unable to find target territory instance {}", targetTerritoryId );
    return;
  }

  player.clearTeleportQuery();
  player.withdrawTeleportInvitation();
  auto task = makeMoveTerritoryTask( player, warpType, targetTerritoryId, targetPos, targetRot, 1000 );
  auto it = m_pending.find( player.getId() );
  if( it != m_pending.end() && it->second.destination != targetTerritoryId )
    discardPending( player.getId() );
  m_pending[ player.getId() ] = { player.getAsPlayer(), task, warpType, player.getTerritoryId(), targetTerritoryId };

  if( warpType == WARP_TYPE_TELEPO )
  {
    sendWarpStart( player, warpType, pTeri->getTerritoryTypeId(), effect );
  }

  player.updatePrevTerritory();
  
  // create warp task
  auto& taskMgr = Common::Service< TaskMgr >::ref();
  taskMgr.queueTask( task );
}

void WarpMgr::requestMoveTerritory( Entity::Player& player, Common::WarpType warpType, uint32_t targetTerritoryId )
{
  requestMoveTerritory( player, warpType, targetTerritoryId, player.getPos(), player.getRot() );
}

void WarpMgr::requestMoveTerritoryType( Entity::Player& player, Common::WarpType warpType, uint32_t targetTerritoryTypeId )
{
  requestMoveTerritoryType( player, warpType, targetTerritoryTypeId, player.getPos(), player.getRot() );
}

void WarpMgr::requestMoveTerritoryType( Entity::Player& player, Common::WarpType warpType, uint32_t targetTerritoryTypeId,
                                        Common::Vector3 targetPos, float targetRot )
{
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();

  auto pTeri = teriMgr.findOrCreateTerritoryByTypeId( targetTerritoryTypeId );
  if( !pTeri )
  {
    Logger::error( "Unable to find target territory instance for type {}", targetTerritoryTypeId );
    return;
  }

  requestMoveTerritory( player, warpType, pTeri->getGuId(), targetPos, targetRot );
}

void WarpMgr::requestPopRange( Entity::Player& player, Common::WarpType warpType, uint32_t popRangeId )
{
  auto pRange = Common::Service< InstanceObjectCache >::ref().getPopRangeInfo( popRangeId );
  if( !pRange )
  {
    Logger::error( "Unable to find warp destination range {}", popRangeId );
    return;
  }

  if( player.getTerritoryTypeId() == pRange->m_territoryTypeId )
    requestWarp( player, warpType, pRange->m_pos, pRange->m_rotation );
  else
    requestMoveTerritoryType( player, warpType, pRange->m_territoryTypeId, pRange->m_pos, pRange->m_rotation );
}

void WarpMgr::requestWarp( Entity::Player& player, Common::WarpType warpType, Common::Vector3 targetPos, float targetRot,
                           Common::WarpEffect effect )
{
  discardPending( player.getId() );
  player.clearTeleportQuery();
  player.withdrawTeleportInvitation();
  auto task = makeWarpTask( player, warpType, targetPos, targetRot, 1000 );
  m_pending[ player.getId() ] = { player.getAsPlayer(), task, warpType, player.getTerritoryId(), 0 };

  // Only the moving client enters the loading state. Observers receive the visual effect.
  sendWarpStart( player, warpType, player.getTerritoryTypeId(), effect );

  auto& taskMgr = Common::Service< TaskMgr >::ref();
  taskMgr.queueTask( task );
}

void WarpMgr::requestLocalAethernet( Entity::Player& player, Common::Vector3 pos, float rot )
{
  sendAethernetDeparture( player );
  discardPending( player.getId() );
  // Give the departure effect one second before WarpStart, just like a cross-zone transfer.
  player.clearTeleportQuery();
  player.withdrawTeleportInvitation();
  auto task = makeWarpTask( player, WarpType::WARP_TYPE_TOWN_TRANSLATE, pos, rot, 1000, true );
  m_pending[ player.getId() ] = { player.getAsPlayer(), task, WarpType::WARP_TYPE_TOWN_TRANSLATE, player.getTerritoryId(), 0 };
  Common::Service< TaskMgr >::ref().queueTask( task );
}

void WarpMgr::cancelWarp( Entity::Player& player )
{
  auto it = m_pending.find( player.getId() );
  if( it == m_pending.end() || it->second.player.lock().get() != &player )
    return;
  discardPending( player.getId() );
}

void WarpMgr::discardPending( uint32_t id )
{
  auto it = m_pending.find( id );
  if( it == m_pending.end() )
    return;
  const auto pending = it->second;
  m_pending.erase( it );
  if( pending.queued && pending.destination && pending.destination != pending.origin )
  {
    auto zone = Common::Service< TerritoryMgr >::ref().getTerritoryByGuId( pending.destination );
    auto duty = zone ? zone->getAsInstanceContent() : nullptr;
    if( duty && duty->isPlayerBound( id ) )
      duty->unbindPlayer( id );
  }
}

Entity::PlayerPtr WarpMgr::beginTransfer( uint32_t id, const Task& task )
{
  auto it = m_pending.find( id );
  if( it == m_pending.end() || it->second.queued.get() != &task )
    return nullptr;
  auto player = it->second.player.lock();
  if( !player || !player->isConnected() || player->getTerritoryId() != it->second.origin )
  {
    discardPending( id );
    return nullptr;
  }
  it->second.queued.reset();
  return player;
}

bool WarpMgr::acknowledgeWarp( Entity::Player& player )
{
  auto it = m_pending.find( player.getId() );
  if( it == m_pending.end() || it->second.queued || it->second.destination || it->second.acknowledged ||
      it->second.player.lock().get() != &player || it->second.origin != player.getTerritoryId() )
    return false;
  // Local Warp is acknowledged before the client finishes loading. Refresh
  // the landing cell once, even if the player stands still after teleporting.
  it->second.acknowledged = true;
  auto zone = Common::Service< TerritoryMgr >::ref().getTerritoryByGuId( player.getTerritoryId() );
  if( zone && zone->getPlayer( player.getId() ).get() == &player )
    zone->updateActorPosition( player );
  return true;
}

bool WarpMgr::finishWarp( Entity::Player& player )
{
  WarpType warpType = WarpType::WARP_TYPE_NORMAL;
  auto it = m_pending.find( player.getId() );
  if( it != m_pending.end() && it->second.player.lock().get() == &player )
  {
    const auto expected = it->second.destination ? it->second.destination : it->second.origin;
    if( it->second.queued || player.getTerritoryId() != expected )
      return false;
    warpType = it->second.type;
    // Entering a landing cell can itself trigger a new transfer.
    if( !it->second.destination && !it->second.acknowledged )
    {
      if( !acknowledgeWarp( player ) )
        return false;
      it = m_pending.find( player.getId() );
      if( it == m_pending.end() || !it->second.acknowledged || it->second.player.lock().get() != &player )
        return false;
    }
    m_pending.erase( it );
  }
  // Login has no WarpInfo. SetLanguage enables visibility before FINISH_LOADING
  // arrives, so the first login acknowledgement still has to release BetweenAreas.
  else if( player.isLoadingComplete() && !player.isLogin() )
    return false;

  bool raiseAnim = player.getStatus() == Common::ActorStatus::Dead ? 1 : 0;

  switch( warpType )
  {
    case WarpType::WARP_TYPE_REISE:
    case WarpType::WARP_TYPE_HOME_POINT:
    case WarpType::WARP_TYPE_EXIT_RANGE:
    {
      if( player.getStatus() == Common::ActorStatus::Dead )
      {
        player.resetHp();
        player.resetMp();
        player.setStatus( Common::ActorStatus::Idle );
        Network::Util::Packet::sendHudParam( player );
      }
      break;
    }
    default:
      break;
  }

  const auto warpFinishAnim = arrivalAnimation( warpType );

  if( !player.getGmInvis() )
    Network::Util::Packet::sendActorControl( player.getInRangePlayerIds(), player.getId(), Appear, warpFinishAnim, raiseAnim );

  Network::Util::Packet::sendActorControlSelf( player, player.getId(), Appear, warpFinishAnim, raiseAnim );
  Network::Util::Packet::sendActorControl( player.getInRangePlayerIds( true ), player.getId(), SetStatus, static_cast< uint8_t >( player.getStatus() ) );

  player.removeCondition( PlayerCondition::BetweenAreas );
  if( !player.getEventCount() && player.hasCondition( PlayerCondition::InNpcEvent ) )
    player.refreshEventConditions();

  Common::Service< WorldServer >::ref().playerEvents().warpFinished.publish( { player, warpType } );
  if( warpType == Common::WARP_TYPE_NORMAL_POS )
    BattleLeve::finishReturn( player );
  return true;
}

bool WarpMgr::hasPendingWarp( const Entity::Player& player ) const
{
  return m_pending.count( player.getId() ) != 0;
}

bool WarpMgr::requestPlayerTeleport( Entity::Player& player, uint16_t aetheryteId, uint8_t teleportType )
{
  return tryTeleport( player, aetheryteId, teleportType );
}

bool WarpMgr::executeTeleportQuery( Entity::Player& player )
{
  const auto query = player.getTeleportQuery();
  player.clearTeleportQuery();
  if( !query.targetAetheryte || query.origin != player.getTerritoryId() || !player.isConnected() || !player.isAlive() ||
      player.hasCondition( PlayerCondition::BetweenAreas ) || hasPendingWarp( player ) ||
      !tryTeleport( player, query.targetAetheryte, 1, &query ) )
  {
    return false;
  }

  return true;
}

bool WarpMgr::tryTeleport( Entity::Player& player, uint16_t aetheryteId, uint8_t teleportType,
                           const Common::PlayerTeleportQuery* quote )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();

  auto aetherData = exdData.getRow< Excel::Aetheryte >( aetheryteId );

  if( !aetherData )
    return false;

  const auto& data = aetherData->data();

  uint32_t popRange = data.PopRange[ 0 ];
  if( teriMgr.isHousingTerritory( data.TerritoryType ) )
  {
    auto land = player.getCharaLandData( Common::LandFlagsSlot::Private );
    int housingIndex = teriMgr.getHousingIndex( data.TerritoryType );
    auto info = exdData.getRow< Excel::HousingLandSet >( housingIndex );

    if( !info || land.landId.landId < 0 || land.landId.landId >= std::size( info->_data.Lands ) )
      return false;

    auto landInfo = info->_data.Lands[ land.landId.landId ];
    popRange = landInfo.ExitPopRange;
  }

  auto& instanceObjectCache = Common::Service< InstanceObjectCache >::ref();
  auto pop = instanceObjectCache.getPopRangeInfo( popRange );

  Common::Vector3 pos{ 0.f, 0.f, 0.f };

  float rot = 0.f;

  if( pop )
  {
    PlayerMgr::sendDebug( player, "Teleport: popRange {0} found!", data.PopRange[ 0 ] );
    pos = pop->m_pos;
    rot = pop->m_rotation;
  }
  else
  {
    PlayerMgr::sendDebug( player, "Teleport: popRange {0} not found in {1}!", data.PopRange[ 0 ], data.TerritoryType );
    return false;
  }

  auto townPlace = exdData.getRow< Excel::PlaceName >( data.TelepoName );
  auto aetherytePlace = exdData.getRow< Excel::PlaceName >( data.TransferName );
  if( townPlace && aetherytePlace )
    PlayerMgr::sendDebug( player, "Teleport: {0} - {1} ({2})",
                          townPlace->getString( townPlace->data().Text.SGL ),
                          aetherytePlace->getString( aetherytePlace->data().Text.SGL ),
                          data.TerritoryType );

  // if it is a teleport in the same zone, we want to do warp instead of moveTerri
  bool sameTerritory = player.getTerritoryTypeId() == data.TerritoryType;

  WarpType warpType = WarpType::WARP_TYPE_NORMAL;
  // TODO: should teleport type be a separate enum?
  if( teleportType == 2 ) // aethernet
  {
    warpType = WarpType::WARP_TYPE_TOWN_TRANSLATE;
  }
  else if( teleportType == 1 ) // teleport
  {
    warpType = WarpType::WARP_TYPE_TELEPO;
  }
  else if( teleportType == 3 ) // return
  {
    warpType = WarpType::WARP_TYPE_EXIT_RANGE;
  }
  else if( teleportType == 4 ) // return dead
  {
    warpType = WarpType::WARP_TYPE_EXIT_RANGE;
  }

  const auto destination = sameTerritory ? teriMgr.getTerritoryByGuId( player.getTerritoryId() )
                                         : teriMgr.getTerritoryByTypeId( data.TerritoryType );
  if( !destination || destination->getTerritoryTypeId() != data.TerritoryType )
    return false;

  // Resolve the landing point and instance before consuming the quoted fare.
  if( quote && quote->useAetheryteTicket )
  {
    if( !player.removeItem( 7569 ) )
      return false;
  }
  else if( quote && quote->cost )
  {
    if( player.getCurrency( CurrencyType::Gil ) < quote->cost )
      return false;
    player.removeCurrency( CurrencyType::Gil, quote->cost );
  }

  // Let the action result play before hiding the caster. A guest has no cast to release.
  if( quote && player.getCurrentAction() )
  {
    WarpInfo landing{ destination->getGuId(), warpType, pos, rot };
    auto task = makeWarpTask( player, landing, *quote, 1000 );
    m_pending[ player.getId() ] = { player.getAsPlayer(), task, warpType, player.getTerritoryId(), landing.m_targetTerritoryId };
    Common::Service< TaskMgr >::ref().queueTask( task );
    return true;
  }

  const auto effect = warpType == WARP_TYPE_TELEPO && !quote ? WarpEffect::Teleport : WarpEffect::Hide;
  if( sameTerritory && teleportType == 2 )
    requestLocalAethernet( player, pos, rot );
  else if( sameTerritory )
    requestWarp( player, warpType, pos, rot, effect );
  else
  {
    if( teleportType == 2 )
      sendAethernetDeparture( player );
    requestMoveTerritory( player, warpType, destination->getGuId(), pos, rot, effect );
  }
  if( quote )
  {
    player.inviteTeleportParty( *quote );
  }
  return true;
}
