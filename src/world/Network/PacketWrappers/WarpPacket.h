#pragma once

#include <Network/GamePacket.h>

#include <ForwardsCommon.h>
#include <Util/Util.h>
#include <Util/UtilMath.h>
#include <Common.h>
#include <Actor/Player.h>
#include <Quest/QuestRequirements.h>
#include <Network/PacketDef/Zone/ServerZoneDef.h>
#include <Network/CommonActorControl.h>
#include "ActorControlPacket.h"
#include "ActorControlSelfPacket.h"

namespace Sapphire::Network::Packets::WorldPackets::Server
{

  // Both full3 (battle 56) and full4 (17) end at sequence FE in
  // territory 153. Only full4 tags the destination. Failed exits use zero.
  inline bool tagQuestExit( uint32_t battle, uint16_t destination, bool cleared )
  {
    return cleared && !( battle == 56 && destination == 153 );
  }

  // The server routes by instance GUID. WarpStart and MoveTerritory use
  // territory types even when two parties occupy separate copies of a duty.
  inline auto makeWarpStart( uint32_t actor, Common::WarpType type, uint16_t territory, bool tagDestination = false,
                             Common::WarpEffect effect = Common::WarpEffect::Hide )
  {
    const bool entry = type == Common::WARP_TYPE_INSTANCE_CONTENT;
    const bool exit = type == Common::WARP_TYPE_CONTENT_END_RETURN;
    const uint32_t destination = exit ? ( tagDestination ? 0x8000u | territory : 0u ) : territory;
    return makeActorControlSelf( actor, ActorControl::WarpStart, exit ? 12u : static_cast< uint32_t >( type ),
                                 static_cast< uint32_t >( type == Common::WARP_TYPE_TOWN_TRANSLATE ? Common::WarpEffect::Teleport : effect ),
                                 entry || exit ? 1u : 0u, destination, 1u );
  }

  inline auto makeWarpDeparture( uint32_t actor, const FFXIVIpcActorControlSelf& start, uint16_t territory, bool crossedZoneLine )
  {
    const bool teleport = start.param1 == Common::WARP_TYPE_TELEPO;
    return makeActorControl( actor, ActorControl::ActorDespawnEffect, teleport ? start.param2 : start.param1,
                             territory, crossedZoneLine, 0, teleport );
  }

  inline uint32_t arrivalAnimation( Common::WarpType type )
  {
    switch( type )
    {
      case Common::WARP_TYPE_INSTANCE_CONTENT:
      case Common::WARP_TYPE_CONTENT_END_RETURN:
      case Common::WARP_TYPE_NORMAL_POS:
        return 0;
      case Common::WARP_TYPE_TOWN_TRANSLATE:
        return 3;
      default:
        return type ? type - 1 : 0;
    }
  }

  // Timeline 140 only moves the model. Reuse the arrival flash on the
  // traveler before the fade without starting a looping teleport cast.
  inline auto makeAethernetDeparture( uint32_t actor )
  {
    return makeActorControlSelf( actor, ActorControl::Appear,
                                 arrivalAnimation( Common::WARP_TYPE_TOWN_TRANSLATE ), 0u );
  }

  class WarpPacket : public ZoneChannelPacket< FFXIVIpcWarp >
  {
  public:
    WarpPacket( uint32_t playerId, Common::WarpType warpType, const Common::Vector3& targetPos, float rotation ) :
      ZoneChannelPacket< FFXIVIpcWarp >( playerId, playerId )
    {
      initialize( warpType, targetPos, rotation );
    };

  private:
    void initialize( Common::WarpType warpType, const Common::Vector3& targetPos, float rotation )
    {
      m_data.Dir = Sapphire::Common::Util::floatToUInt16Rot( rotation );
      m_data.Type = warpType;
      m_data.x = targetPos.x;
      m_data.y = targetPos.y;
      m_data.z = targetPos.z;
    };
  };
  template< typename... Args >
  std::shared_ptr< WarpPacket > makeWarp( Args... args )
  {
    return std::make_shared< WarpPacket >( args... );
  }

  // Local transfers (including the Solar) do not send another InitZone.
  // Only the moving client should load its own quest-dependent layer.
  inline auto makeSelfWarp( Entity::Player& player, Common::WarpType type, const Common::Vector3& pos, float rotation )
  {
    auto packet = makeWarp( player.getId(), type, pos, rotation );
    packet->data().LayerSet = World::QuestRequirements::storyLayerSet( player, player.getTerritoryTypeId() );
    return packet;
  }
}

