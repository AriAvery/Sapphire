#include "Fate.h"

#include <algorithm>
#include <Actor/EventObject.h>
#include <Actor/Player.h>
#include <Event/EventDefs.h>
#include <Manager/EventMgr.h>
#include <Manager/FateMgr.h>
#include <Manager/MgrUtil.h>
#include <Network/CommonActorControl.h>
#include <Network/Util/FatePacket.h>
#include <Network/Util/PacketUtil.h>
#include <Util/Util.h>
#include <Util/UtilMath.h>

using namespace Sapphire;
using namespace Sapphire::Network::ActorControl;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::Network::Util::Packet;

namespace Sapphire::World
{
  void Fate::spawnCollection()
  {
    auto pZone = pEncounter->getTeriPtr();
    const auto& collection = *config().collection;
    for( const auto& [ layout, pos ] : collection.positions )
    {
      auto pObject = Entity::make_EventObject( pZone->getNextEObjId(), collection.object, 0, layout, 0, pos, 0.f, "", 0 );
      pObject->setFateId( config().id );
      pObject->setScale( 1.f );
      objects.emplace( pObject->getId(), pObject );
      pZone->addEObj( pObject );
    }
  }

  void Fate::clearCollection()
  {
    for( const auto& [ id, pObject ] : objects )
      pEncounter->getTeriPtr()->removeActor( pObject );
    objects.clear();
    deliveryDeadline = 0;
    for( auto& [ id, participant ] : participants )
    {
      participant.itemCount = 0;
      participant.recent.fill( 0 );
      participant.nextPickup = 0;
    }
  }

  bool Fate::receiveItem( Entity::Player& player, uint32_t amount )
  {
    if( !amount || !player.isAlive() || deliveryDeadline || !config().collection )
      return false;
    auto& count = participants.at( player.getId() ).itemCount;
    if( count >= stackMax )
      return false;

    amount = std::min< uint32_t >( amount, stackMax - count );
    // A previous introduction or empty-inventory conversation must not
    // suppress the first hand-in if the collector is still selected.
    if( !count )
      participants.at( player.getId() ).prompted = false;
    count += static_cast< uint8_t >( amount );
    sendFateInventory( player, config().id, count );
    sendActorControlSelf( player, player.getId(), ObtainFateItem, config().collection->item, amount );
    return true;
  }

  void Fate::collect( Entity::Player& player, uint32_t actorId, uint64_t time )
  {
    if( status != Common::FateStatus::Active || deliveryDeadline || !config().collection || !canInteract( player, time ) )
      return;
    auto node = objects.find( actorId );
    if( node == objects.end() || Common::Util::distance( player.getPos(), node->second->getPos() ) > InteractionRange )
      return;

    auto& participant = participants.at( player.getId() );
    if( const auto seconds = config().collection->reuseSeconds )
    {
      // The Heavensturn mortar is the only pickup. Sending its ID to the
      // client's three-object history would disable it for the rest of the run.
      if( time >= participant.nextPickup && receiveItem( player, 1 ) )
        participant.nextPickup = time + seconds * 1000ULL;
      return;
    }

    // The client keeps the last three accessed entity IDs unavailable per player.
    auto& recent = participant.recent;
    if( std::find( recent.begin(), recent.end(), actorId ) != recent.end() || !receiveItem( player, 1 ) )
      return;
    std::rotate( recent.begin(), recent.begin() + 1, recent.end() );
    recent.back() = actorId;

    auto pPacket = makeZonePacket< FFXIVIpcFateAccessCollectionEventObject >( player.getId() );
    pPacket->data().fateId = config().id;
    pPacket->data().entityId = actorId;
    Manager::server().queueForPlayer( player.getCharacterId(), pPacket );
  }

  void Fate::openDialogue( Entity::Player& player, uint32_t actorId )
  {
    auto& events = Common::Service< Manager::EventMgr >::ref();
    events.eventStart( player, actorId, Common::FATE_DIRECTOR_ID, Event::EventHandler::Talk, 0, 0 );
    onTalk( player, actorId );
    events.checkEvent( player, Common::FATE_DIRECTOR_ID );
  }

  void Fate::onTalk( Entity::Player& player, uint32_t actorId )
  {
    const auto& fateConfig = config();
    const bool collection = fateConfig.collection.has_value();
    if( ( !collection && !fateConfig.introDialogue ) || !canInteract( player, Common::Util::getTimeMs() ) )
      return;

    auto& eventMgr = Common::Service< Manager::EventMgr >::ref();
    const auto id = fateConfig.id;
    if( auto pNpc = getStarter( player ); pNpc && pNpc->getId() == actorId )
    {
      participants.at( player.getId() ).prompted = true;
      if( !collection )
      {
        if( status == Common::FateStatus::Preparing )
          eventMgr.playScene( player, Common::FATE_DIRECTOR_ID, Introduction, HIDE_HOTBAR, { id, fateConfig.introDialogue } );
        else if( status == Common::FateStatus::Active && fateConfig.activeDialogue )
          eventMgr.playScene( player, Common::FATE_DIRECTOR_ID, Dialogue, HIDE_HOTBAR, { id, fateConfig.activeDialogue } );
        return;
      }

      const auto& items = *fateConfig.collection;
      if( status == Common::FateStatus::Preparing )
      {
        if( items.intro != items.empty )
        {
          eventMgr.playScene( player, Common::FATE_DIRECTOR_ID, Introduction, HIDE_HOTBAR, { id, items.intro } );
          return;
        }

        // A plain dialogue has no confirmation widget. Recheck the starter on a normal return.
        std::weak_ptr< Encounter::Encounter > encounter = pEncounter;
        eventMgr.playScene( player, Common::FATE_DIRECTOR_ID, Introduction, HIDE_HOTBAR, { id, items.intro },
                            [ encounter, id, actorId ]( Entity::Player& actor, const Event::SceneResult& result ) {
                              if( result.sceneId != Introduction || result.errorCode || result.numOfResults || result.actorId != actorId )
                                return;
                              auto pRun = encounter.lock();
                              if( !pRun )
                                return;
                              auto pZone = pRun->getTeriPtr();
                              if( pZone->getGuId() == actor.getTerritoryId() && pZone->getFateMgr() )
                                pZone->getFateMgr()->handleCommand( actor, PacketCommand::FATE_START, id, actorId );
                            } );
        return;
      }

      const bool hasItems = participants.at( player.getId() ).itemCount != 0;
      const auto request = deliveryDeadline ? items.extra : items.request;
      const auto empty = deliveryDeadline ? items.complete : items.empty;
      eventMgr.playScene( player, Common::FATE_DIRECTOR_ID, hasItems ? Request : Dialogue, HIDE_HOTBAR, { id, hasItems ? request : empty } );
      return;
    }

    if( !collection )
      return;

    auto node = objects.find( actorId );
    if( node == objects.end() || deliveryDeadline || Common::Util::distance( player.getPos(), node->second->getPos() ) > InteractionRange )
      return;

    if( Common::Util::getTimeMs() < participants.at( player.getId() ).nextPickup )
      return;

    // A scene may return after a zone transfer or after another run has started.
    std::weak_ptr< Encounter::Encounter > encounter = pEncounter;
    eventMgr.playScene( player, Common::FATE_DIRECTOR_ID, Gather, NO_DEFAULT_CAMERA, { id, 0 },
                        [ encounter, id ]( Entity::Player& actor, const Event::SceneResult& result ) {
                          if( result.sceneId != Gather || result.errorCode || ( result.numOfResults && result.getResult( 0 ) ) || actor.getFateId() != id )
                            return;
                          auto pRun = encounter.lock();
                          if( !pRun )
                            return;
                          auto pZone = pRun->getTeriPtr();
                          if( pZone->getGuId() == actor.getTerritoryId() && pZone->getFateMgr() )
                            pZone->getFateMgr()->onCollect( actor, static_cast< uint32_t >( result.actorId ) );
                        } );
  }

  bool Fate::deliver( Entity::Player& player, uint32_t actorId, uint32_t item, uint32_t quantity, uint64_t time )
  {
    if( !config().collection || status != Common::FateStatus::Active || !canInteract( player, time ) ||
        item != config().collection->item || !quantity )
      return false;

    auto& participant = participants.at( player.getId() );
    auto pNpc = getStarter( player );
    if( !pNpc || pNpc->getId() != actorId || quantity > participant.itemCount )
      return false;

    participant.itemCount -= static_cast< uint8_t >( quantity );
    sendFateInventory( player, config().id, participant.itemCount );
    participant.credit += quantity;
    advance( quantity, time );
    return true;
  }
}// namespace Sapphire::World
