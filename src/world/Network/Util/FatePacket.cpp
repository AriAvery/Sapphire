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
  void sendFateProgress( Entity::Player& player, const Sapphire::World::Fate& fate )
  {
    // Control 155 updates the cached percentage. The 3.3 client refreshes
    // the active duty objective when it receives the context work packet.
    const auto fateId = fate.config().id;
    sendActorControlSelf( player, player.getId(), SetFateProgress, fateId, fate.progress );
    auto pPacket = std::make_shared< FateContextWorkPacket >( player.getId(), fateId, fate.progress, fate.defenseTotal, fate.defenseRemaining );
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

  void sendFateActor( Entity::Player& player, const Sapphire::World::Fate& fate, uint32_t actorId )
  {
    enum ActorFlag : uint32_t
    {
      Talk = 1,
      CheckLevel = 2
    };

    const uint32_t flags = fate.status == Common::FateStatus::Preparing ? Talk : Talk | CheckLevel;
    sendActorControlSelf( player, player.getId(), RegisterFateActor, actorId, flags );
  }

  static void sendFateTime( Entity::Player& player, const Sapphire::World::Fate& fate )
  {
    auto pTime = makeZonePacket< FFXIVIpcFateSyncLimitTime >( player.getId() );
    pTime->data() = {};
    pTime->data().fateId = fate.config().id;
    pTime->data().start = fate.startEpoch;
    pTime->data().duration = fate.startEpoch ? fate.config().duration : 0;
    if( fate.config().collection && fate.deliveryDeadline )
    {
      pTime->data().duration = fate.config().collection->graceSeconds;
    }
    server().queueForPlayer( player.getCharacterId(), pTime );
  }

  static void sendFateNpc( Entity::Player& player, const Sapphire::World::Fate& fate )
  {
    const auto& config = fate.config();
    const bool waiting = fate.status == Common::FateStatus::Preparing;
    const bool collection = config.collection.has_value();
    const bool dialogue = !collection && config.introDialogue != 0;
    const bool activeActor = collection || config.activeDialogue != 0;
    if( !config.startLayout || ( !waiting && !activeActor ) )
    {
      return;
    }

    if( auto pNpc = fate.pEncounter->getBNpc( config.startLayout ) )
    {
      if( waiting ? ( collection || dialogue ) : activeActor )
      {
        sendFateActor( player, fate, pNpc->getId() );
      }
      if( waiting )
      {
        sendActorControl( player, player.getId(), SetFateMotivationNpc, config.id, pNpc->getId() );
      }
      else if( activeActor )
      {
        sendActorControl( player, player.getId(), SetFateObjectiveNpc, config.id, pNpc->getId() );
      }
    }
  }

  void sendFateTransition( Entity::Player& player, const Sapphire::World::Fate& fate )
  {
    const auto state = fate.deliveryDeadline ? Common::FateStatus::Completed : fate.status;
    const bool immediate = fate.config().start == World::Encounter::FateStart::Immediate;
    if( fate.deliveryDeadline || ( state == Common::FateStatus::Active && !immediate ) )
    {
      sendFateTime( player, fate );
    }
    sendActorControl( player, player.getId(), SetFateState, fate.config().id, static_cast< uint8_t >( state ) );
    if( state == Common::FateStatus::Starting && immediate )
    {
      sendFateTime( player, fate );
    }
    if( state == Common::FateStatus::Preparing || state == Common::FateStatus::Active )
    {
      sendFateNpc( player, fate );
    }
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

    if( fate.status == Common::FateStatus::Active )
    {
      sendFateTime( player, fate );
    }
    sendActorControlSelf( player, player.getId(), SetFateState, id, static_cast< uint8_t >( fate.status ) );
    sendFateNpc( player, fate );
    if( fate.status == Common::FateStatus::Preparing )
    {
      return;
    }

    sendFateProgress( player, fate );
    if( fate.config().collection )
    {
      sendFateInventory( player, id, fate.participants.at( player.getId() ).itemCount );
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
