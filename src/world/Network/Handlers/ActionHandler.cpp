#include <Common.h>
#include <Exd/ExdData.h>
#include <Network/GamePacket.h>
#include <Network/PacketDef/Zone/ClientZoneDef.h>

#include <Actor/Player.h>
#include <Action/AdditionalActions.h>
#include <Service.h>

#include "Network/GameConnection.h"

#include "Manager/ActionMgr.h"
#include "Manager/PlayerMgr.h"
#include "Manager/TerritoryMgr.h"
#include "Territory/InstanceContent.h"
#include "Territory/Dungeon.h"

using namespace Sapphire::Common;
using namespace Sapphire::World::Manager;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Client;

namespace
{
  Sapphire::World::Dungeon* castrumDungeon( Sapphire::Entity::Player& player )
  {
    auto& teriMgr = Sapphire::Common::Service< Sapphire::World::Manager::TerritoryMgr >::ref();
    auto pZone = teriMgr.getTerritoryByGuId( player.getTerritoryId() );
    auto duty = pZone ? pZone->getAsInstanceContent() : nullptr;
    if( !duty || !duty->isPlayerBound( player.getId() ) || duty->getInstanceContentId() != 15 )
      return nullptr;
    return &duty->getDungeon();
  }
}

void Sapphire::Network::GameConnection::actionRequest( const Packets::FFXIVARR_PACKET_RAW& inPacket,
                                                       Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< FFXIVIpcActionRequest >( inPacket );

  const auto type = packet.data().ActionKind;
  const auto actionId = packet.data().ActionKey;
  const auto requestId = packet.data().RequestId;
  const auto targetId = packet.data().Target;

  PlayerMgr::sendDebug( player, "Skill type: {0}, requestId: {1}, actionId: {2}, targetId: {3}", type, requestId, actionId, targetId );

  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto& actionMgr = Common::Service< World::Manager::ActionMgr >::ref();

  switch( type )
  {
    case Common::ActionKind::ACTION_KIND_PET:
      player.summon().command( player, actionId, targetId );
      break;
    default:
    {
      PlayerMgr::sendDebug( player, "Skill type {0} not supported. Defaulting to normal action", type );
    }
    case Common::ActionKind::ACTION_KIND_NORMAL:
    {
      if( type == Common::ActionKind::ACTION_KIND_NORMAL && actionId == 1437 && castrumDungeon( player ) )
        return;

      auto action = exdData.getRow< Excel::Action >( actionId );

      // ignore invalid actions
      if( !action )
        return;

      auto category = static_cast< Common::ActionCategory >( action->data().Category );

      if( category  == Common::ActionCategory::ItemManipulation )
        actionMgr.handleItemManipulationAction( player, actionId, requestId );
      else if( World::Action::AdditionalActions::canUse( player, actionId ) )
        actionMgr.handleTargetedAction( player, actionId, targetId, requestId );
      break;
    }

    case Common::ActionKind::ACTION_KIND_ITEM:
    {
      // Item actions use one slot number across all four bags. Hotbar actions can omit it.
      constexpr uint16_t slotsPerBag = 25;
      const auto slot = packet.data().Arg;
      if( slot == UINT16_MAX )
      {
        actionMgr.handleItemAction( player, actionId, UINT16_MAX, UINT16_MAX, requestId );
      }
      else if( slot < ( Bag3 + 1 ) * slotsPerBag )
      {
        actionMgr.handleItemAction( player, actionId, slot % slotsPerBag, slot / slotsPerBag, requestId );
      }
      break;
    }

    case Common::ActionKind::ACTION_KIND_EVENT_ITEM:
    {
      auto action = exdData.getRow< Excel::EventItem >( actionId );
      if( !action )
        return;
      
      actionMgr.handleEventItemAction( player, actionId, action, requestId, targetId );
      break;
    }

    case Common::ActionKind::ACTION_KIND_MOUNT:
    {
      auto action = exdData.getRow< Excel::Action >( 4 );
      if( !action )
        return;

      actionMgr.handleMountAction( player, static_cast< uint16_t >( actionId ), action, targetId, requestId );
      break;
    }
  }
}

void Sapphire::Network::GameConnection::selectGroundActionRequest( const Packets::FFXIVARR_PACKET_RAW& inPacket, Entity::Player& player )
{
  const auto packet = ZoneChannelPacket< FFXIVIpcSelectGroundActionRequest >( inPacket );

  const auto type = packet.data().ActionKind;
  const auto actionId = packet.data().ActionKey;
  const auto requestId = packet.data().RequestId;
  const auto pos = packet.data().Pos;

  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto& actionMgr = Common::Service< World::Manager::ActionMgr >::ref();

  switch( type )
  {
    case Common::ActionKind::ACTION_KIND_PET:
    {
      Common::Vector3 point{ pos.x, pos.y, pos.z };
      player.summon().command( player, actionId, Common::INVALID_GAME_OBJECT_ID64, &point );
      break;
    }
    case Common::ActionKind::ACTION_KIND_NORMAL:
    {
      PlayerMgr::sendDebug( player, "Skill type: {0}, requestId: {1}, actionId: {2}, x:{3}, y:{4}, z:{5}",
                            type, requestId, actionId, pos.x, pos.y, pos.z );

      if( actionId == 1437 )
      {
        if( auto* dungeon = castrumDungeon( player ) )
        {
          dungeon->fireCastrumGun( player, Common::Vector3{ pos.x, pos.y, pos.z }, requestId );
          break;
        }
      }

      if( !World::Action::AdditionalActions::canUse( player, actionId ) )
        return;

      actionMgr.handlePlacedAction( player, actionId, pos, requestId );
      break;
    }

    case Common::ActionKind::ACTION_KIND_EVENT_ITEM:
    {
      PlayerMgr::sendDebug( player, "Skill type: {0}, requestId: {1}, actionId: {2}, x:{3}, y:{4}, z:{5}",
                            type, requestId, actionId, pos.x, pos.y, pos.z );

      Common::Vector3 targetPos = { pos.x, pos.y, pos.z };
      auto action = exdData.getRow< Excel::EventItem >( actionId );
      if( !action )
        return;
      actionMgr.handlePlacedEventItemAction( player, actionId, action, requestId, targetPos );
      break;
    }

    default:
    {
      // todo: find out if there are any other action types which actually use this handler
      PlayerMgr::sendDebug( player, "Skill type {0} not supported by aoe action handler!", type );
    }
  }


}
