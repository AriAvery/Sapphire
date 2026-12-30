#pragma once

#include <Network/GamePacket.h>
#include "Actor/Player.h"
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <ForwardsCommon.h>

namespace Sapphire::Network::Packets::WorldPackets::Server
{

  /**
  * @brief Packet sent to set a players state, this impacts which actions he can perform.
  */
  class ConditionPacket : public ZoneChannelPacket< FFXIVIpcCondition >
  {
  public:
    explicit ConditionPacket( const Entity::Player& player ) : ZoneChannelPacket< FFXIVIpcCondition >( player.getId(), player.getId() )
    {
      static_assert( sizeof( m_data.conditionFlags ) == Common::ARRSIZE_CONDITION );
      memcpy( m_data.conditionFlags, player.getConditions().data(), sizeof( m_data.conditionFlags ) );
      m_data.__padding1 = 0;
    }
  };

}
