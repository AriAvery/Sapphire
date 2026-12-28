#pragma once

#include <Network/CommonActorControl.h>
#include "ActorControlSelfPacket.h"

namespace Sapphire::Network::Packets::WorldPackets::Server
{
  inline auto makeDismountResult( uint32_t rider, uint32_t request )
  {
    // The rider matches the response against the low byte of the request.
    return makeActorControlSelf( rider, ActorControl::ReceiveDismountResult, static_cast< uint8_t >( request ), 0 );
  }
}
