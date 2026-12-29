#pragma once

#include <Action/Action.h>
#include <Actor/Chara.h>
#include <Network/GamePacket.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <Util/UtilMath.h>

namespace Sapphire::Network::Packets::WorldPackets::Server
{
  class ActorCastPacket : public ZoneChannelPacket< FFXIVIpcActorCast >
  {
  public:
    explicit ActorCastPacket( const Sapphire::World::Action::Action& action ) :
      ZoneChannelPacket< FFXIVIpcActorCast >( action.getCastActorId() )
    {
      m_data.Action = static_cast< uint16_t >( action.getId() );
      m_data.ActionKey = action.getActionKey();
      m_data.ActionKind = action.getActionKind();
      m_data.CastTime = static_cast< float >( action.getDisplayedCastTime() ) / 1000.f;
      m_data.Target = static_cast< uint32_t >( action.getTargetId() );
      // RequestCast carries radians even though ActionResult packs its rotation.
      m_data.Dir = action.getRot();
      const auto& pos = action.getPos();
      m_data.TargetPos[ 0 ] = Common::Util::floatToUInt16( pos.x );
      m_data.TargetPos[ 1 ] = Common::Util::floatToUInt16( pos.y );
      m_data.TargetPos[ 2 ] = Common::Util::floatToUInt16( pos.z );
    }
  };
}// namespace Sapphire::Network::Packets::WorldPackets::Server
