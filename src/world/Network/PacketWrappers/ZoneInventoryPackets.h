#pragma once

#include <Common.h>
#include <array>
#include "ActorControlSelfPacket.h"
#include <Network/CommonActorControl.h>
#include <Network/PacketContainer.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>

namespace Sapphire::Network::Packets::WorldPackets::Server
{
  // Login metadata, before the item snapshot. These are client display
  // slots for scrips and Centurio Seals, separate from saved currency bags.
  inline auto makeCurrencySetup( uint32_t actor )
  {
    constexpr uint32_t items[] = { 10308, 10309, 10310, 10311, 10307 };
    std::array< std::shared_ptr< ActorControlSelfPacket >, std::size( items ) + 2 > packets;
    for( uint32_t slot = 0; slot < std::size( items ); ++slot )
    {
      packets[ slot ] = makeActorControlSelf( actor, ActorControl::SetCurrencyAmount, slot, items[ slot ] );
    }
    for( uint32_t i = 0; i < 2; ++i )
    {
      packets[ std::size( items ) + i ] = makeActorControlSelf( actor, ActorControl::SetCurrencyLimitCounter, i );
    }
    return packets;
  }

  struct ZoneItemMessage : FFXIVIpcBasePacket< ItemMessage >
  {
    uint32_t contextId;
    uint32_t operation;
    uint32_t storage;
    uint32_t reserved;
  };

  struct ZoneInventoryPackets
  {
    std::shared_ptr< ZoneChannelPacket< ZoneItemMessage > > message;
    std::shared_ptr< ZoneChannelPacket< FFXIVIpcItemOperation > > handIn;
    std::shared_ptr< ZoneChannelPacket< FFXIVIpcItemOperation > > equipment;
    std::shared_ptr< ZoneChannelPacket< FFXIVIpcItemOperationBatch > > batch;

    ZoneInventoryPackets( uint32_t actor, uint32_t sequence )
    {
      message = makeZonePacket< ZoneItemMessage >( actor );
      message->data().contextId = UINT32_MAX;
      message->data().operation = 3;
      message->data().storage = Common::GearSet0;

      handIn = makeZonePacket< FFXIVIpcItemOperation >( actor );
      auto& create = handIn->data();
      create.contextId = sequence;
      create.operationType = Common::ITEM_OPERATION_TYPE_CREATESTORAGE;
      create.srcEntity = actor;
      create.srcStorageId = Common::HandIn;
      create.srcContainerIndex = create.dstContainerIndex = -1;
      create.dstEntity = Common::INVALID_GAME_OBJECT_ID;
      create.dstStorageId = UINT32_MAX;

      equipment = makeZonePacket< FFXIVIpcItemOperation >( actor );
      auto& equip = equipment->data();
      equip.contextId = sequence;
      equip.operationType = Common::ITEM_OPERATION_TYPE_EQUIPMANNEQUIN;
      equip.srcEntity = equip.dstEntity = actor;
      equip.srcStorageId = equip.dstStorageId = Common::GearSet0;
      equip.srcContainerIndex = equip.dstContainerIndex = -1;

      batch = makeZonePacket< FFXIVIpcItemOperationBatch >( actor );
      auto& end = batch->data();
      end.contextId = end.operationId = sequence;
      // All 68 zone batches end with type 5, distinct from either operation.
      end.operationType = Common::ITEM_OPERATION_TYPE_CREATEITEM;
      end.packetNum = 3;
    }
  };
}
