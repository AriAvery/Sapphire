#include "FatePacket.h"
#include "PacketUtil.h"

#include <cmath>
#include <Fate/Fate.h>
#include <Manager/MgrUtil.h>
#include <Network/CommonActorControl.h>
#include <Network/PacketWrappers/FateContextWorkPacket.h>

using namespace Sapphire::World::Manager;
using namespace Sapphire::Network::ActorControl;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;

namespace Sapphire::Network::Util::Packet
{
  void sendFateProgress( Entity::Player& player, uint16_t fateId, uint8_t progress )
  {
    // Control 155 updates the cached percentage. The 3.3 client refreshes
    // the active duty objective when it receives the context work packet.
    sendActorControlSelf( player, player.getId(), SetFateProgress, fateId, progress );
    auto pPacket = std::make_shared< FateContextWorkPacket >( player.getId(), fateId, progress );
    server().queueForPlayer( player.getCharacterId(), pPacket );
  }

  void sendFateInventory( Entity::Player& player, uint16_t fateId, uint8_t count )
  {
    auto pPacket = makeZonePacket< FFXIVIpcFatePcWork >( player.getId() );
    pPacket->data() = {};
    pPacket->data().fateId = fateId;
    pPacket->data().itemCount = count;
    server().queueForPlayer( player.getCharacterId(), pPacket );
  }

  void sendFateActor( Entity::Player& player, uint32_t actorId )
  {
    constexpr uint32_t collectorFlags = 3;
    sendActorControlSelf( player, player.getId(), RegisterFateActor, actorId, collectorFlags );
  }

  void sendFateContext( Entity::Player& player, const Sapphire::World::Fate& fate )
  {
    const auto id = fate.config().id;
    const auto& center = fate.definition.position;
    const auto& bounds = fate.definition.position2;
    auto pRange = makeZonePacket< FFXIVIpcFateActiveRange >( player.getId() );
    auto& range = pRange->data();
    range = {};
    range.fateId = id;
    range.actorId = Common::INVALID_GAME_OBJECT_ID;
    range.radius = static_cast< uint16_t >( std::lround( bounds.x * 100 ) );
    range.height = static_cast< uint16_t >( std::lround( bounds.y * 100 ) );
    range.position[ 0 ] = std::lround( center.x * 100 );
    range.position[ 1 ] = std::lround( center.y * 100 );
    range.position[ 2 ] = std::lround( center.z * 100 );
    server().queueForPlayer( player.getCharacterId(), pRange );

    auto pTime = makeZonePacket< FFXIVIpcFateSyncLimitTime >( player.getId() );
    pTime->data() = {};
    pTime->data().fateId = id;
    pTime->data().start = fate.startEpoch;
    pTime->data().duration = fate.startEpoch ? fate.config().duration : 0;
    if( fate.config().collection && fate.deliveryDeadline )
      pTime->data().duration = fate.config().collection->graceSeconds;
    server().queueForPlayer( player.getCharacterId(), pTime );

    sendActorControlSelf( player, player.getId(), SetFateState, id, static_cast< uint8_t >( fate.status ) );
    sendFateProgress( player, id, fate.progress );
    if( fate.config().collection )
    {
      sendFateInventory( player, id, fate.participants.at( player.getId() ).itemCount );
      if( auto pNpc = fate.pEncounter->getBNpc( fate.config().startLayout ) )
      {
        sendFateActor( player, pNpc->getId() );
        const bool waiting = fate.status == Common::FateStatus::Preparing;
        sendActorControl( player, player.getId(), SetFateMotivationNpc, id, waiting ? pNpc->getId() : Common::INVALID_GAME_OBJECT_ID );
        sendActorControl( player, player.getId(), SetFateObjectiveNpc, id, waiting ? Common::INVALID_GAME_OBJECT_ID : pNpc->getId() );
      }
    }
  }

  void sendFateReward( Entity::Player& player, uint16_t fateId, uint8_t rank, uint32_t exp, uint32_t gil, uint32_t seals )
  {
    auto pPacket = makeZonePacket< FFXIVIpcFateReward >( player.getId() );
    auto& result = pPacket->data();
    result = {};
    result.fateId = fateId;
    result.flags = 1;
    result.rank = rank;
    result.exp = exp;
    result.gil = gil;
    result.seals = seals;
    server().queueForPlayer( player.getCharacterId(), pPacket );
  }
}// namespace Sapphire::Network::Util::Packet
