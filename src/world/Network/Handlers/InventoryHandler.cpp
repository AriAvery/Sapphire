#include <Common.h>
#include <Network/CommonNetwork.h>
#include <Network/GamePacket.h>
#include <Logging/Logger.h>
#include <Network/PacketContainer.h>
#include <Network/PacketDef/Zone/ClientZoneDef.h>

#include <Network/PacketDef/Zone/Loot.h>
#include <Manager/TerritoryMgr.h>
#include <Territory/Dungeon.h>
#include <Territory/InstanceContent.h>

#include "Network/Util/PacketUtil.h"
#include "Network/GameConnection.h"
#include "Network/PacketWrappers/ServerNoticePacket.h"
#include "Network/PacketWrappers/UpdateInventorySlotPacket.h"

#include "Actor/Player.h"

#include "Session.h"
#include "WorldServer.h"
#include <Service.h>

using namespace Sapphire::Common;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::Network::Packets::WorldPackets::Client;

void Sapphire::Network::GameConnection::treasureCheckCommand( const Packets::FFXIVARR_PACKET_RAW& inPacket,
                                                             Entity::Player& player )
{
  if( inPacket.data.size() < sizeof( FFXIVARR_IPC_HEADER ) + sizeof( FFXIVIpcTreasureCheckCommand ) )
    return;

  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );
  auto pInstance = pZone ? pZone->getAsInstanceContent() : nullptr;
  if( !pInstance )
    return;

  const auto packet = ZoneChannelPacket< FFXIVIpcTreasureCheckCommand >( inPacket );
  pInstance->getDungeon().openTreasure( player, packet.data().TreasureId );
}

void Sapphire::Network::GameConnection::selectLootAction( const Packets::FFXIVARR_PACKET_RAW& inPacket,
                                                          Entity::Player& player )
{
  if( inPacket.data.size() < sizeof( FFXIVARR_IPC_HEADER ) + sizeof( FFXIVIpcSelectLootAction ) )
    return;

  auto& teriMgr = Common::Service< World::Manager::TerritoryMgr >::ref();
  auto pZone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );
  auto pInstance = pZone ? pZone->getAsInstanceContent() : nullptr;
  if( !pInstance )
    return;

  const auto packet = ZoneChannelPacket< FFXIVIpcSelectLootAction >( inPacket );
  const auto& data = packet.data();
  const auto result = pInstance->getDungeon().selectLoot( player, data.TreasureId, data.Slot, data.Action );
  if( !result.empty() )
    Util::Packet::sendChat( player, Common::ChatType::SystemMessage, result );
}

void Sapphire::Network::GameConnection::itemOperation( const Packets::FFXIVARR_PACKET_RAW& inPacket,
                                                       Entity::Player& player )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  const auto packet = ZoneChannelPacket< FFXIVIpcClientInventoryItemOperation >( inPacket );

  const auto operationType = packet.data().OperationType;
  const auto splitCount = packet.data().DstStack;

  const auto fromSlot = packet.data().SrcContainerIndex;
  const auto fromContainer = packet.data().SrcStorageId;
  const auto toSlot = packet.data().DstContainerIndex;
  const auto toContainer = packet.data().DstStorageId;

  const auto contextId = packet.data().ContextId;

  auto ackPacket = makeZonePacket< FFXIVIpcItemOperationBatch >( player.getId() );
  ackPacket->data().contextId = contextId;
  ackPacket->data().operationType = operationType;
  server.queueForPlayer( player.getCharacterId(), ackPacket );

  Logger::debug( "OperationType: {0}", operationType );

  const auto refresh = [ & ]( uint16_t storage, int16_t index ) {
    if( index >= 0 && player.isValidInventoryContainer( storage ) )
      server.queueForPlayer( player.getCharacterId(), makeSlotUpdate( player, storage, index, contextId ) );
  };

  // These fixed slots are managed by the currency and crystal paths, never by UID moves.
  if( fromContainer == Common::InventoryType::Currency || toContainer == Common::InventoryType::Currency ||
      fromContainer == Common::InventoryType::Crystal || toContainer == Common::InventoryType::Crystal )
    return;

  switch( operationType )
  {

    case Common::ITEM_OPERATION_TYPE::ITEM_OPERATION_TYPE_DELETEITEM: // discard item action
    {
      player.discardItem( fromContainer, fromSlot );
    }
      break;

    case Common::ITEM_OPERATION_TYPE::ITEM_OPERATION_TYPE_MOVEITEM: // move item action
    {
      if( !player.isValidInventoryContainer( fromContainer ) ||
          !player.isValidInventoryContainer( toContainer ) )
        return;

      player.moveItem( fromContainer, fromSlot, toContainer, toSlot );
      if( player.getItemAt( fromContainer, fromSlot ) )
      {
        refresh( fromContainer, fromSlot );
        refresh( toContainer, toSlot );
      }
    }
      break;

    case ITEM_OPERATION_TYPE::ITEM_OPERATION_TYPE_SWAPITEM: // swap item action
    {
      const auto [ storage, index ] = player.swapItem( fromContainer, fromSlot, toContainer, toSlot );
      if( index < 0 || storage != fromContainer )
      {
        refresh( fromContainer, fromSlot );
        refresh( toContainer, toSlot );
        refresh( storage, index );
      }
    }
      break;

    case ITEM_OPERATION_TYPE::ITEM_OPERATION_TYPE_MERGEITEM: // merge stack action
    {
      player.mergeItem( fromContainer, fromSlot, toContainer, toSlot );
    }
      break;

    case ITEM_OPERATION_TYPE::ITEM_OPERATION_TYPE_SPLITITEM: // split stack action
    {
      player.splitItem( fromContainer, fromSlot, toContainer, toSlot, splitCount );
    }
      break;

    default:
      break;

  }
}

