#pragma once

#include <Network/CommonActorControl.h>
#include "ActorControlPacket.h"

namespace Sapphire::Network::Packets::WorldPackets::Server
{
  inline auto makeStatusLoss( uint32_t actor, uint32_t status, uint16_t parameter, uint32_t source )
  {
    // Sign-extend the stored parameter for the status loss log.
    const int32_t value = parameter < 0x8000 ? parameter : static_cast< int32_t >( parameter ) - 0x10000;
    return makeActorControl( actor, ActorControl::StatusEffectLose, status, static_cast< uint32_t >( value ), source );
  }
}
