#pragma once

#include <Network/GamePacket.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>

namespace Sapphire::Network::Packets::WorldPackets::Server
{
  class FateContextWorkPacket : public ZoneChannelPacket< FFXIVIpcFateContextWork >
  {
  public:
    FateContextWorkPacket( uint32_t playerId, uint16_t fateId, uint8_t progress, uint8_t defenseTotal = 0, uint8_t defenseRemaining = 0 ) :
      ZoneChannelPacket< FFXIVIpcFateContextWork >( playerId, playerId )
    {
      m_data = {};
      m_data.fateId = fateId;
      m_data.progress = progress;
      // 3.3 objective type 12 reads the shared maximum and the first remaining count.
      m_data.work[ 1 ] = defenseTotal;
      m_data.work[ 2 ] = defenseRemaining;
    }
  };
}
