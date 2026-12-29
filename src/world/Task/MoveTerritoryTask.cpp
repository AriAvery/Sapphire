#include "MoveTerritoryTask.h"

#include <cstdio>
#include <Config/ConfigMgr.h>
#include <Logging/Logger.h>
#include <Actor/Player.h>
#include <WorldServer.h>
#include <Service.h>

#include <Manager/FateMgr.h>
#include <Manager/TerritoryMgr.h>
#include <Territory/Territory.h>
#include <Territory/InstanceContent.h>
#include <Territory/QuestBattle.h>
#include <Network/PacketWrappers/WarpPacket.h>
#include <xiv_offline/OfflineParty.h>
#include <Network/PacketContainer.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>

#include <Network/CommonActorControl.h>
#include <Network/PacketWrappers/ActorControlSelfPacket.h>
#include <Network/PacketWrappers/ActorControlPacket.h>

using namespace Sapphire::World;
using namespace Sapphire::World::Manager;
using namespace Sapphire::Common;
using namespace Sapphire::Network::ActorControl;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

MoveTerritoryTask::MoveTerritoryTask( Entity::Player& player, Common::WarpType warpType,
                                      uint32_t targetTerritoryId, Common::Vector3 targetPos, float targetRot, uint64_t delayTime ) : Task( delayTime )
{
  m_playerId = player.getId();
  m_warpInfo = { targetTerritoryId, warpType, targetPos, targetRot };
}

void MoveTerritoryTask::onQueue()
{
  Logger::debug( { __FUNCTION__ } );
}

void MoveTerritoryTask::execute()
{
  auto& server = Common::Service< WorldServer >::ref();
  auto& teriMgr = Common::Service< TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( m_warpInfo.m_targetTerritoryId );
  auto& warps = Common::Service< WarpMgr >::ref();
  auto pPlayer = warps.beginTransfer( m_playerId, *this );
  if( !pPlayer )
    return;
  auto pInstance = pZone ? pZone->getAsInstanceContent() : nullptr;

  if( !pZone || ( pInstance && !pInstance->isPlayerBound( m_playerId ) ) )
  {
    Logger::warn( "Cancelled transfer of player {} to territory {}", m_playerId, m_warpInfo.m_targetTerritoryId );
    warps.cancelWarp( *pPlayer );
    if( m_warpInfo.m_warpType == WarpType::WARP_TYPE_INSTANCE_CONTENT && !pPlayer->hasCondition( PlayerCondition::BoundByDuty ) )
      OfflineParty::endDuty( *pPlayer );
    pPlayer->removeCondition( Common::PlayerCondition::BetweenAreas );
    return;
  }

  pPlayer->setTargetId( Common::INVALID_GAME_OBJECT_ID64 );
  pPlayer->setStance( Common::Stance::Passive );
  pPlayer->setAutoattack( false );

  // The client can discard the director as soon as the zone transfer begins.
  auto pCurrent = teriMgr.getTerritoryByGuId( pPlayer->getTerritoryId() );
  if( pCurrent && pCurrent->getFateMgr() )
    pCurrent->getFateMgr()->clearPlayer( *pPlayer );

  auto inRangePlayerIds = pPlayer->getInRangePlayerIds();

  const auto destination = pZone->getTerritoryTypeId();
  const auto battle = pCurrent ? pCurrent->getAsQuestBattle() : nullptr;
  auto warpStart = makeWarpStart( pPlayer->getId(), m_warpInfo.m_warpType, destination,
                                  battle && tagQuestExit( battle->getQuestBattleId(), destination,
                                                          battle->getState() == Sapphire::Event::Director::DutyFinished ) );
  server.queueForPlayer( pPlayer->getCharacterId(), warpStart );

  // Followers need to continue past the last position to reach the exit range.
  const bool crossedZoneLine = m_warpInfo.m_warpType == WARP_TYPE_NORMAL_POS;
  server.queueForPlayers( inRangePlayerIds, makeActorControl( pPlayer->getId(), ActorDespawnEffect, warpStart->data().param1,
                                                             destination, crossedZoneLine, 0, m_warpInfo.m_warpType == WARP_TYPE_TELEPO ? 1 : 0 ) );

  pPlayer->setCondition( Common::PlayerCondition::BetweenAreas );

  // Recorded content entries and exits proceed from WarpStart directly to InitZone.
  if( m_warpInfo.m_warpType != WARP_TYPE_INSTANCE_CONTENT && m_warpInfo.m_warpType != WARP_TYPE_CONTENT_END_RETURN )
  {
    auto moveTerritoryPacket = makeZonePacket< WorldPackets::Server::FFXIVIpcMoveTerritory >( pPlayer->getId() );
    moveTerritoryPacket->data().index = -1;
    moveTerritoryPacket->data().territoryType = 0x8000u | destination;
    moveTerritoryPacket->data().zoneId = destination; // Matches InitZonePacket::ZoneId.
    moveTerritoryPacket->data().worldId = server.getWorldId();
    moveTerritoryPacket->data().landId = -1;
    moveTerritoryPacket->data().landSetId = -1;
    moveTerritoryPacket->data().landTerritoryId = -1;
    auto& configMgr = Common::Service< Common::ConfigMgr >::ref();
    const auto worldName = configMgr.getValue< std::string >( "General", "WorldName", "Sapphire" );
    auto& name = moveTerritoryPacket->data().worldName;
    std::snprintf( name, sizeof( name ), "%s", worldName.c_str() );
    server.queueForPlayer( pPlayer->getCharacterId(), moveTerritoryPacket );
  }

  pPlayer->Chara::setPos( m_warpInfo.m_targetPos, false );
  pPlayer->setRot( m_warpInfo.m_targetRot );

  pPlayer->setOnEnterEventDone( false );

  if( !teriMgr.movePlayer( *pZone, *pPlayer ) )
  {
    // todo: this will require proper handling, for now just return the player to their previous area
    pPlayer->setPos( pPlayer->getPrevPos(), false );

    auto pZone1 = teriMgr.getTerritoryByTypeId( pPlayer->getPrevTerritoryTypeId() );
    if( !pZone1 || !teriMgr.movePlayer( *pZone1, *pPlayer ) )
      return;
  }
}

std::string MoveTerritoryTask::toString()
{
  return fmt::format( "MoveTerritoryTask: Player#{}, TerritoryId#{}, ElapsedTimeMs: {}", m_playerId, m_warpInfo.m_targetTerritoryId, getDelayTimeMs() );
}


