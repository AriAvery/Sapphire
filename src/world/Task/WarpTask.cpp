#include "WarpTask.h"

#include <Logging/Logger.h>
#include <Actor/Player.h>
#include <WorldServer.h>
#include <Service.h>
#include <Network/PacketWrappers/WarpPacket.h>

#include <Manager/TerritoryMgr.h>
#include <Manager/PlayerMgr.h>

using namespace Sapphire::World;
using namespace Sapphire::World::Manager;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

WarpTask::WarpTask( Entity::Player& player, Common::WarpType warpType,
                    Common::Vector3 targetPos, float targetRot, uint64_t delayTime, bool startFade ) :
  Task( delayTime ), m_startFade( startFade )
{
  m_playerId = player.getId();
  m_warpInfo = { 0, warpType, targetPos, targetRot };
}

WarpTask::WarpTask( Entity::Player& player, const Manager::WarpInfo& landing, const Common::PlayerTeleportQuery& query,
                    uint64_t delayTime ) :
  Task( delayTime ),
  m_warpInfo( landing ),
  m_playerId( player.getId() ),
  m_startFade( true ),
  m_teleport( query )
{
}

void WarpTask::onQueue()
{
  Logger::debug( { __FUNCTION__ } );
}

void WarpTask::execute()
{
  auto& server = Common::Service< WorldServer >::ref();
  auto pPlayer = Common::Service< WarpMgr >::ref().beginTransfer( m_playerId, *this );
  if( !pPlayer )
    return;

  if( m_startFade )
  {
    auto& warps = Common::Service< WarpMgr >::ref();
    const auto& info = m_warpInfo;
    if( m_teleport && info.m_targetTerritoryId != pPlayer->getTerritoryId() )
    {
      warps.requestMoveTerritory( *pPlayer, info.m_warpType, info.m_targetTerritoryId, info.m_targetPos, info.m_targetRot );
    }
    else
    {
      warps.requestWarp( *pPlayer, info.m_warpType, info.m_targetPos, info.m_targetRot );
    }
    if( m_teleport )
    {
      pPlayer->inviteTeleportParty( *m_teleport );
    }
    return;
  }

  // A local warp retains the territory and actor IDs. End the old impact lifetime
  // only when the winning task actually moves the player.
  pPlayer->invalidatePendingImpacts();
  auto inRangePlayerIds = pPlayer->getInRangePlayerIds();
  if( !inRangePlayerIds.empty() )
    server.queueForPlayers( inRangePlayerIds, makeWarp( pPlayer->getId(), m_warpInfo.m_warpType,
                                                        m_warpInfo.m_targetPos, m_warpInfo.m_targetRot ) );
  auto warpPacket = makeSelfWarp( *pPlayer, m_warpInfo.m_warpType, m_warpInfo.m_targetPos, m_warpInfo.m_targetRot );
  if( warpPacket->data().LayerSet )
    Logger::info( "Warp territory {} story layer {}", pPlayer->getTerritoryTypeId(), warpPacket->data().LayerSet );
  server.queueForPlayer( pPlayer->getCharacterId(), warpPacket );

  // Player::setPos broadcasts a second Warp with type zero.
  pPlayer->Chara::setPos( m_warpInfo.m_targetPos, false );
  pPlayer->setRot( m_warpInfo.m_targetRot );
}

std::string WarpTask::toString()
{
  return fmt::format( "WarpTask: Player#{}, TerritoryId#{}, ElapsedTimeMs: {}", m_playerId, m_warpInfo.m_targetTerritoryId, getDelayTimeMs() );
}


