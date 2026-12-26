#include <Common.h>
#include <xiv_offline/Cactpot.h>
#include <xiv_offline/JumboCactpot.h>
#include <Util/Util.h>
#include <Util/UtilMath.h>
#include <Service.h>

#include "EventMgr.h"
#include "FateMgr.h"
#include "TerritoryMgr.h"
#include "PlayerMgr.h"
#include "Event/EventHandler.h"
#include "Event/EventDefs.h"
#include "Event/SceneFlags.h"

#include <Exd/ExdData.h>

#include "Network/GameConnection.h"
#include "Network/PacketWrappers/ServerNoticePacket.h"
#include "Network/PacketWrappers/EventStartPacket.h"
#include "Network/PacketWrappers/EventPlayPacket.h"
#include "Network/PacketWrappers/EventFinishPacket.h"
#include "Network/PacketWrappers/EventResumePacket.h"
#include "Network/PacketWrappers/EventNoticePacket.h"
#include "Network/PacketWrappers/QuestUpdatePacket.h"

#include "Territory/InstanceObjectCache.h"

#include "Territory/Territory.h"
#include "Territory/InstanceContent.h"

#include "Action/EventAction.h"
#include "Action/EventItemAction.h"
#include "WorldServer.h"
#include "Actor/Player.h"
#include <Script/ScriptMgr.h>

#include "DatCategories/InstanceObjectParser.h"

using namespace Sapphire;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::World::Manager;

std::string EventMgr::getEventName( uint32_t eventId )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();
  uint16_t eventType = eventId >> 16;

  auto unknown = std::string{ "unknown" };

  switch( eventType )
  {
    case Event::EventHandler::EventHandlerType::Quest:
    {
      auto questInfo = exdData.getRow< Excel::Quest >( eventId );
      if( !questInfo )
        return unknown + "Quest";

      std::string name = questInfo->getString( questInfo->data().Script );
      std::size_t pos = name.find_first_of( '_' );

      return name.substr( 0, pos );
    }
    case Event::EventHandler::EventHandlerType::CustomTalk:
    {
      auto customTalkInfo = exdData.getRow< Excel::CustomTalk >( eventId );
      if( !customTalkInfo )
        return unknown + "CustomTalk";

      std::string name = customTalkInfo->getString( customTalkInfo->data().Script );
      std::size_t pos = name.find_first_of( '_' );

      return name.substr( 0, pos );
    }
    case Event::EventHandler::EventHandlerType::Opening:
    {
      auto openingInfo = exdData.getRow< Excel::Opening >( eventId );
      if( openingInfo )
        return openingInfo->getString( openingInfo->data().Script );
      return unknown + "Opening";
    }
    case Event::EventHandler::EventHandlerType::Aetheryte:
    {
      auto aetherInfo = exdData.getRow< Excel::Aetheryte >( eventId & 0xFFFF );
      if( !aetherInfo )
        return "unknownAetheryte";
      if( aetherInfo->data().Telepo )
        return "Aetheryte";
      return "Aethernet";
    }
    case Event::EventHandler::EventHandlerType::ICDirector:
    {
      // auto contentInfo = pExdData->get< Sapphire::Data::InstanceContent >( eventId & 0xFFFF );
      return "InstanceContentDirector#" + std::to_string( eventId & 0xFFFF );
    }
    case Event::EventHandler::EventHandlerType::QuestBattleDirector:
    {
      auto qbInfo = exdData.getRow< Excel::QuestBattle >( eventId & 0xFFFF );
      if( !qbInfo )
        return "unknown";
      auto questInfo = exdData.getRow< Excel::Quest >( qbInfo->data().Quest );
      if( !questInfo )
        return "unknown";

      std::string name = questInfo->getString( questInfo->data().Text.Name );
      std::string remove( ",â˜…_ '()[]-\x1a\x1\x2\x1f\x1\x3.:" );
      Common::Util::eraseAllIn( name, remove );
      if( !name.empty() )
        name[ 0 ] = static_cast< char >( toupper( static_cast< unsigned char >( name[ 0 ] ) ) );
      return name;
    }


    case Event::EventHandler::EventHandlerType::Warp:
    {
      auto warpInfo = exdData.getRow< Excel::Warp >( eventId );
      if( warpInfo )
      {
        auto warpLogic = exdData.getRow< Excel::WarpLogic >( warpInfo->data().Logic );
        if( warpLogic )
        {
          if( warpLogic->getString( warpLogic->data().Script ).empty() )
            return "WarpTaxi";
          else
            return warpLogic->getString( warpLogic->data().Script );
        }
      }

      return unknown + "Warp"; //who know
    }

    case Event::EventHandler::EventHandlerType::ChocoboTaxiStand:
      return "ChocoboTaxiStand";

    case Event::EventHandler::EventHandlerType::Shop:
    {
      return "GilShop" + std::to_string( eventId );
    }

    case Event::EventHandler::EventHandlerType::GCShop:
      return "GCShop" + std::to_string( eventId );

    case Event::EventHandler::EventHandlerType::SwitchTalk:
    {
      return "FcTalk";
    }
    default:
    {
      return unknown;
    }
  }
}

std::string EventMgr::getErrorCodeName( uint8_t errorCode )
{
  switch( errorCode )
  {
    case Common::EventSceneError::EVENT_SCENE_SUCCESS:
    {
      return "SUCCESS";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_LUA_ERRRUN:
    {
      return "LUA_ERRRUN";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_LUA_ERRSYNTAX:
    {
      return "LUA_ERRSYNTAX";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_LUA_ERRMEM:
    {
      return "LUA_ERRMEM";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_LUA_ERRERR:
    {
      return "LUA_ERRERR";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_USER_CANCEL:
    {
      return "USER_CANCEL";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_SERVER_ABORT:
    {
      return "SERVER_ABORT";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_RELOAD:
    {
      return "RELOAD";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_LUA_THREAD_BUSY:
    {
      return "LUA_THREAD_BUSY";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_TARGET_CHANGED:
    {
      return "TARGET_CHANGED";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_CLIENT_ABORT:
    {
      return "CLIENT_ABORT";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_TARGET_LOST:
    {
      return "TARGET_LOST";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_BEFORE_PLAY:
    {
      return "BEFORE_PLAY";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_BIND_CHARACTER:
    {
      return "BIND_CHARACTER";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_TARGET_MOVE:
    {
      return "TARGET_MOVE";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_SCRIPT_NOT_READY:
    {
      return "SCRIPT_NOT_READY";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_TARGET_WARP:
    {
      return "TARGET_WARP";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_BIND_OBJECT:
    {
      return "BIND_OBJECT";
    }
    case Common::EventSceneError::EVENT_SCENE_ERROR_MAX:
    {
      return "MAX";
    }
    default:
    {
      return std::string{ "unknown" };
    }
  }
}

uint32_t EventMgr::getActorBaseId( uint32_t eventActorId )
{
  auto& instanceObjectCache = Common::Service< InstanceObjectCache >::ref();
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto levelInfo = exdData.getRow< Excel::Level >( eventActorId );
  if( levelInfo )
    return levelInfo->data().BaseId;
  else if( auto pObj = instanceObjectCache.getEObj( eventActorId ) )
    return pObj->header.BaseId;
  else if( auto pNpc = instanceObjectCache.getENpc( eventActorId ) )
    return pNpc->header.BaseId;

  return 0;
}

void EventMgr::dispatchSceneReturn( Entity::Player& player, Event::SceneResult& result )
{
  const auto eventId = result.eventId;
  auto pEvent = player.getEvent( eventId );
  // A late return must not consume the next scene's callback or end its cutscene.
  if( !pEvent || !pEvent->acceptsReturn( result.sceneId ) )
    return;

  pEvent->setSceneState( Event::EventHandler::SceneState::Idle );
  result.actorId = pEvent->getActorId();
  if( ( eventId >> 16 ) == Event::EventHandler::EventHandlerType::Quest )
  {
    const auto questId = static_cast< uint16_t >( eventId );
    const auto slot = player.getQuestIndex( questId );
    World::Quest offer( questId, 0, 0 );
    auto& quest = slot < 0 ? offer : player.getQuestByIndex( slot );
    if( auto callback = pEvent->getQuestEventReturnCallback() )
    {
      const auto previous = quest;
      callback( quest, player, result );
      // Completing a quest may clear or reuse its slot during the callback.
      if( quest.getId() == questId && quest != previous )
        player.updateQuest( quest );
    }
    else if( auto chain = pEvent->getQuestSceneChainCallback() )
      chain( quest, player );
  }
  else if( auto callback = pEvent->getEventReturnCallback() )
    callback( player, result );
  else if( auto chain = pEvent->getSceneChainCallback() )
    chain( player );

  if( player.getEvent( eventId ) == pEvent )
    checkEvent( player, eventId );
}

void EventMgr::handleReturnEventScene( Entity::Player& player, uint32_t eventId, uint16_t sceneId, uint8_t errorCode,
                                       uint8_t numOfResults, const std::vector< uint32_t >& results )
{
  PlayerMgr::sendDebug( player, "eventId: {0} ({0:08X}) scene: {1}, errorCode: {2} numArgs: {3}",
                        eventId, sceneId, getErrorCodeName( errorCode ), numOfResults );

  uint8_t index = 0;
  for( auto r : results )
  {
    PlayerMgr::sendDebug( player, "arg#{0}: {1} ({1:08X})", index++, r );
  }

  Event::SceneResult result{};
  result.eventId = eventId;
  result.sceneId = sceneId;
  result.errorCode = errorCode;
  result.numOfResults = numOfResults;
  result.results = results;
  dispatchSceneReturn( player, result );
}

void EventMgr::handleYieldEventScene( Entity::Player& player, uint32_t eventId, uint16_t sceneId, uint8_t resumeId,
                                      uint8_t numOfResults, const std::vector< uint32_t >& results )
{
  if( eventId == Common::FATE_DIRECTOR_ID )
  {
    auto pZone = Common::Service< TerritoryMgr >::ref().getTerritoryByGuId( player.getTerritoryId() );
    if( pZone && pZone->getFateMgr() )
      pZone->getFateMgr()->onYield( player, sceneId, resumeId, numOfResults, results );
    return;
  }

  auto& scriptMgr = Common::Service< Scripting::ScriptMgr >::ref();
  std::string eventName = getEventName( eventId );

  PlayerMgr::sendDebug( player, "eventId: {0} ({0:08X}) scene: {1}, resumeId: {2} numArgs: {3}",
                        eventId, sceneId, resumeId, numOfResults );

  uint8_t index = 0;
  for( auto r : results )
  {
    PlayerMgr::sendDebug( player, "arg#{0}: {1} ({1:08X})", index++, r );
  }

  // Interactive scenes can exchange several numeric requests before returning.
  // Only pass the declared arguments, excluding the packet's unused capacity.
  if( auto event = player.getEvent( eventId ); event && event->getSceneYieldCallback() )
  {
    if( !event->acceptsReturn( sceneId ) )
      return;
    std::vector< uint32_t > args;
    if( numOfResults <= results.size() )
      args.assign( results.begin(), results.begin() + numOfResults );
    if( eventId == Cactpot::BrokerId && numOfResults > results.size() )
      return;
    auto response = event->getSceneYieldCallback()( player, resumeId, args );
    // The jumbo cactpot broker confirms a ticket purchase with yield 6
    // and resumes the scene with 20.
    if( eventId == JumboCactpot::BrokerId && sceneId == 9 && resumeId == 6 && args.size() == 1 )
    {
      event->setSceneYieldCallback( nullptr );
      resumeScene( player, eventId, sceneId, 20, std::move( response ) );
      return;
    }
    // The broker confirms a purchase with yield 5 and opens the ticket with resume 19.
    if( eventId == Cactpot::BrokerId && sceneId == 0 )
    {
      if( !response.empty() )
      {
        // The callback has already run; drop it so a repeated request
        // cannot invoke it a second time.
        event->setSceneYieldCallback( nullptr );
        resumeScene( player, eventId, sceneId, 19, std::move( response ) );
        Cactpot::restoreReveals( player );
      }
      else
      {
        resumeScene( player, eventId, sceneId, 0, std::move( response ) );
      }
      return;
    }

    resumeScene( player, eventId, sceneId, resumeId, std::move( response ) );
    return;
  }

  std::string tmp{};
  if( !scriptMgr.onYield( player, eventId, sceneId, resumeId, tmp, 0 ) )
  {
    PlayerMgr::sendDebug( player, "Yield not implemented in script, sending default" );
  }
}

void EventMgr::handleYieldStringEventScene( Entity::Player& player, uint32_t eventId, uint16_t sceneId,
                                            uint8_t resumeId, const std::string& resultString )
{
  if( auto event = player.getEvent( eventId ); event && event->getSceneStringYieldCallback() )
  {
    if( !event->acceptsReturn( sceneId ) )
      return;
    auto callback = event->getSceneStringYieldCallback();
    resumeScene( player, eventId, sceneId, resumeId, callback( player, resumeId, resultString ) );
    return;
  }

  auto& scriptMgr = Common::Service< Scripting::ScriptMgr >::ref();
  std::string eventName = getEventName( eventId );

  PlayerMgr::sendDebug( player, "eventId: {0} ({0:08X}) scene: {1}, resumeId: {2} resultString: {3}",
                        eventId, sceneId, resumeId, resultString );

  if( !scriptMgr.onYield( player, eventId, sceneId, resumeId, resultString, 0 ) )
  {
    PlayerMgr::sendDebug( player, "Yield not implemented in script, sending default" );
  }
}

void EventMgr::handleYieldStringIntEventScene( Entity::Player& player, uint32_t eventId, uint16_t sceneId,
                                               uint8_t resumeId,
                                               const std::string& resultString, uint64_t resultInt )
{
  auto& scriptMgr = Common::Service< Scripting::ScriptMgr >::ref();
  std::string eventName = getEventName( eventId );

  PlayerMgr::sendDebug( player, "eventId: {0} ({0:08X}) scene: {1}, resumeId: {2} resultString: {3} resultInt: {4}",
                        eventId, sceneId, resumeId, resultString, resultInt );

  if( !scriptMgr.onYield( player, eventId, sceneId, resumeId, resultString, resultInt ) )
  {
    PlayerMgr::sendDebug( player, "Yield not implemented in script, sending default" );
  }
}

void EventMgr::handleReturnStringEventScene( Entity::Player& player, uint32_t eventId, uint16_t sceneId,
                                             const std::string& resultString )
{
  PlayerMgr::sendDebug( player, "eventId: {0} ({0:08X}) scene: {1}, string: {2} ", eventId, sceneId, resultString );

  Event::SceneResult result{};
  result.eventId = eventId;
  result.sceneId = sceneId;
  result.resultString = resultString;
  dispatchSceneReturn( player, result );
}

void EventMgr::handleReturnIntAndStringEventScene( Entity::Player& player, uint32_t eventId, uint16_t sceneId,
                                                   const std::string& resultString, uint64_t resultInt )
{
  PlayerMgr::sendDebug( player, "eventId: {0} ({0:08X}) scene: {1}, string: {2}, resultInt: {3}", eventId, sceneId,
                        resultString, resultInt );

  Event::SceneResult result{};
  result.eventId = eventId;
  result.sceneId = sceneId;
  result.resultString = resultString;
  result.intResult = resultInt;
  dispatchSceneReturn( player, result );
}


void EventMgr::checkEvent( Sapphire::Entity::Player& player, uint32_t eventId )
{
  auto pEvent = player.getEvent( eventId );

  if( pEvent && !pEvent->hasPlayedScene() )
    eventFinish( player, eventId, 1 );
}


void EventMgr::eventFinish( Sapphire::Entity::Player& player, uint32_t eventId, uint32_t freePlayer )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  auto pEvent = player.getEvent( eventId );

  if( !pEvent )
  {
    Logger::error( "Could not find event #{0}, event has not been started!", eventId );
    return;
  }

  if( pEvent->getEventType() != Event::EventHandler::Nest )
  {
    for( const auto& entry : player.getEventListRef() )
    {
      if( entry.second->getEventType() == Event::EventHandler::Nest )
      {
        player.refreshEventConditions();
        return;
      }
    }
  }

  auto finish = [ & ]( const Event::EventHandlerPtr& pHandler ) {
    server.queueForPlayer( player.getCharacterId(),
                           std::make_shared< EventFinishPacket >( player.getId(), pHandler->getId(),
                                                                  pHandler->getEventType(), pHandler->getEventParam() ) );
    player.removeEvent( pHandler->getId() );
  };

  // Retire this handler before the callback. It may immediately reuse the same event id.
  finish( pEvent );
  if( pEvent->getEventType() == Event::EventHandler::Nest )
  {
    if( auto callback = pEvent->getEventFinishCallback() )
      callback( player, pEvent->getActorId() );
    else
    {
      const auto remaining = player.getEventListRef();
      for( const auto& entry : remaining )
      {
        if( !entry.second->hasPlayedScene() )
          finish( entry.second );
      }
    }
  }

  player.refreshEventConditions( freePlayer == 1 );
  if( pEvent->getType() == Event::EventHandler::Shop || pEvent->getType() == Event::EventHandler::Quest )
  {
    using Flag = Common::PlayerCondition;
    Logger::info( "[EventFinish] handler={} events={} occupied={} loadingComplete={} betweenAreas={} betweenAreas43={}",
                  eventId, player.getEventCount(), player.isOccupiedByEvent(), player.isLoadingComplete(),
                  player.hasCondition( Flag::BetweenAreas ), player.hasCondition( Flag::BetweenAreas43 ) );
  }
}

void EventMgr::eventStart( Entity::Player& player, uint64_t actorId, uint32_t eventId,
                           Event::EventHandler::EventType eventType, uint8_t eventParam1,
                           uint32_t eventParam2, Event::EventHandler::EventFinishCallback callback )
{
  auto& server = Common::Service< World::WorldServer >::ref();
  auto newEvent = Event::make_EventHandler( actorId, eventId, eventType, eventParam2 );
  newEvent->setEventFinishCallback( std::move( callback ) );
  player.addEvent( newEvent );

  // The client pushes the handler before receiving its occupation state.
  server.queueForPlayer( player.getCharacterId(), std::make_shared< EventStartPacket >( player.getId(), actorId,
                           eventId, eventType, eventParam1, eventParam2 ) );
  player.refreshEventConditions();
}

void EventMgr::eventActionStart( Entity::Player& player, uint32_t eventId, uint32_t action,
                                 World::Action::ActionCallback finishCallback,
                                 World::Action::ActionCallback interruptCallback,
                                 uint64_t additional )
{
  auto pEventAction = World::Action::make_EventAction( player.getAsChara(), eventId, action, finishCallback,
                                                       interruptCallback, additional );

  auto pEvent = player.getEvent( eventId );

  if( !pEvent && player.getEventCount() )
  {
    // We're trying to play a nested event, need to start it first.
    eventStart( player, player.getId(), eventId, Event::EventHandler::Nest, 0, 0 );
  }
  else if( !pEvent )
  {
    Logger::error( "Could not find event #{0}, event has not been started!", eventId );
    return;
  }

  player.setCurrentAction( pEventAction );
  pEventAction->start();
}

void EventMgr::eventItemActionStart( Entity::Player& player, uint32_t eventId, uint32_t action,
                                     uint32_t sequence, uint64_t targetId )
{
  auto& exdData = Common::Service< Data::ExdData >::ref();

  auto eventItemData = exdData.getRow< Excel::EventItem >( action );
  if( !eventItemData )
  {
    Logger::error( "Could not find eventItem #{0}", action );
    return;
  }

  auto pEventItemAction = World::Action::make_EventItemAction( player.getAsChara(), eventId,
                                                               exdData.getRow< Excel::EventItem >( action ), sequence,
                                                               targetId );

  player.setCurrentAction( pEventItemAction );

  pEventItemAction->onStart();
}

bool EventMgr::checkHitEobject( Entity::Player& player, Common::Vector3 targetPos,
                                Common::QuestEobject Eobject )
{
  return player.getTerritoryTypeId() == Eobject.teri && Sapphire::Common::Util::distance( targetPos, Eobject.pos ) <
         2.0f + Eobject.radius;
}

void EventMgr::playScene( Entity::Player& player, uint32_t eventId, uint32_t scene, uint32_t flags,
                          std::vector< uint32_t > values,
                          Event::EventHandler::SceneReturnCallback eventCallback )
{
  auto pEvent = bootstrapSceneEvent( player, eventId );
  if( !pEvent )
    return;

  pEvent->setEventReturnCallback( eventCallback );
  pEvent->setSceneChainCallback( nullptr );
  pEvent->getScenePlayParams()->setParams( scene, values );

  sendEventPlay( player, eventId, scene, flags );
}

void EventMgr::resumeScene( Entity::Player& player, uint32_t eventId, uint32_t scene, uint8_t yieldId,
                            std::vector< uint32_t > values )
{
  FFXIVPacketBasePtr pPacket = nullptr;
  size_t paramCount = values.size();

  assert( paramCount <= 255 );

  if( paramCount <= 2 )
    pPacket = std::move( std::make_shared< EventResume2Packet >( player, eventId, scene, yieldId, values ) );
  else if( paramCount <= 4 )
    pPacket = std::move( std::make_shared< EventResume4Packet >( player, eventId, scene, yieldId, values ) );
  else if( paramCount <= 8 )
    pPacket = std::move( std::make_shared< EventResume8Packet >( player, eventId, scene, yieldId, values ) );
  else if( paramCount <= 16 )
    pPacket = std::move( std::make_shared< EventResume16Packet >( player, eventId, scene, yieldId, values ) );
  else if( paramCount <= 32 )
    pPacket = std::move( std::make_shared< EventResume32Packet >( player, eventId, scene, yieldId, values ) );
  else if( paramCount <= 64 )
    pPacket = std::move( std::make_shared< EventResume64Packet >( player, eventId, scene, yieldId, values ) );
  else if( paramCount <= 128 )
    pPacket = std::move( std::make_shared< EventResume128Packet >( player, eventId, scene, yieldId, values ) );
  else if( paramCount <= 255 )
    pPacket = std::move( std::make_shared< EventResume255Packet >( player, eventId, scene, yieldId, values ) );
  
  if( !pPacket )
  {
    Logger::error( "EventMgr::resumeScene failed to build packet for paramCount={}", paramCount );
    return;
  }

  auto& server = Common::Service< World::WorldServer >::ref();
  server.queueForPlayer( player.getCharacterId(), pPacket );
}

void EventMgr::playScene( Entity::Player& player, uint32_t eventId, uint32_t scene, uint32_t flags,
                          Event::EventHandler::SceneReturnCallback eventCallback )
{
  auto pEvent = bootstrapSceneEvent( player, eventId );
  if( !pEvent )
    return;

  pEvent->setEventReturnCallback( std::move( eventCallback ) );
  pEvent->setSceneChainCallback( nullptr );

  sendEventPlay( player, eventId, scene, flags );
}

void EventMgr::playQuestScene( Entity::Player& player, uint32_t eventId, uint32_t scene, uint32_t flags,
                               Event::EventHandler::QuestSceneReturnCallback eventCallback )
{
  auto pEvent = bootstrapSceneEvent( player, eventId );
  if( !pEvent )
    return;

  pEvent->setQuestEventReturnCallback( std::move( eventCallback ) );
  pEvent->setQuestSceneChainCallback( nullptr );

  sendEventPlay( player, eventId, scene, flags );
}

void EventMgr::playSceneChain( Entity::Player& player, uint32_t eventId, uint32_t scene, uint32_t flags,
                               Sapphire::Event::EventHandler::SceneChainCallback sceneChainCallback )
{
  auto pEvent = bootstrapSceneEvent( player, eventId );
  if( !pEvent )
    return;

  pEvent->setSceneChainCallback( std::move( sceneChainCallback ) );
  pEvent->setEventReturnCallback( nullptr );

  sendEventPlay( player, eventId, scene, flags );
}

void EventMgr::playSceneChain( Entity::Player& player, uint32_t eventId, uint32_t scene, uint32_t flags,
                               std::vector< uint32_t > values,
                               Sapphire::Event::EventHandler::SceneChainCallback sceneChainCallback )
{
  auto pEvent = bootstrapSceneEvent( player, eventId );
  if( !pEvent )
    return;

  pEvent->setSceneChainCallback( sceneChainCallback );
  pEvent->setEventReturnCallback( nullptr );
  pEvent->getScenePlayParams()->setParams( scene, values );

  sendEventPlay( player, eventId, scene, flags );
}

void EventMgr::playQuestSceneChain( Entity::Player& player, uint32_t eventId, uint32_t scene, uint32_t flags,
                                    Sapphire::Event::EventHandler::QuestSceneChainCallback sceneChainCallback )
{
  auto pEvent = bootstrapSceneEvent( player, eventId );
  if( !pEvent )
    return;

  pEvent->setQuestSceneChainCallback( std::move( sceneChainCallback ) );
  pEvent->setEventReturnCallback( nullptr );
  pEvent->setQuestEventReturnCallback( nullptr );

  sendEventPlay( player, eventId, scene, flags );
}

bool EventMgr::sendEventPlay( Entity::Player& player, uint32_t eventId, uint32_t scene, uint32_t flags )
{
  auto pEvent = player.getEvent( eventId );

  if( !pEvent )
    return false;

  // Use the same flags for every EventPlay size and for server-side occupancy.
  flags = Event::sceneFlags( pEvent->getId(), static_cast< uint16_t >( scene ), flags );
  FFXIVPacketBasePtr pPacket = nullptr;
  size_t paramCount = 0;
  if( auto pEventParams = pEvent->getScenePlayParams()->getParams( scene ) )
    paramCount = pEventParams->size();

  assert( paramCount <= 255 );

  if( paramCount <= 2 )
    pPacket = std::move(
      std::make_shared< EventPlayPacket2 >( player, pEvent->getActorId(), pEvent->getId(), scene, flags ) );
  else if( paramCount <= 4 )
    pPacket = std::move(
      std::make_shared< EventPlayPacket4 >( player, pEvent->getActorId(), pEvent->getId(), scene, flags ) );
  else if( paramCount <= 8 )
    pPacket = std::move(
      std::make_shared< EventPlayPacket8 >( player, pEvent->getActorId(), pEvent->getId(), scene, flags ) );
  else if( paramCount <= 16 )
    pPacket = std::move(
      std::make_shared< EventPlayPacket16 >( player, pEvent->getActorId(), pEvent->getId(), scene, flags ) );
  else if( paramCount <= 32 )
    pPacket = std::move(
      std::make_shared< EventPlayPacket32 >( player, pEvent->getActorId(), pEvent->getId(), scene, flags ) );
  else if( paramCount <= 64 )
    pPacket = std::move(
      std::make_shared< EventPlayPacket64 >( player, pEvent->getActorId(), pEvent->getId(), scene, flags ) );
  else if( paramCount <= 128 )
    pPacket = std::move(
      std::make_shared< EventPlayPacket128 >( player, pEvent->getActorId(), pEvent->getId(), scene, flags ) );
  else if( paramCount <= 255 )
    pPacket = std::move(
      std::make_shared< EventPlayPacket255 >( player, pEvent->getActorId(), pEvent->getId(), scene, flags ) );
  
  if( !pPacket )
  {
    Logger::error( "EventMgr: failed to allocate event packet for paramCount={}", paramCount );
    return false;
  }

  using State = Event::EventHandler::SceneState;
  pEvent->setSceneState( flags & CONDITION_CUTSCENE ? State::Cutscene : State::Playing, static_cast< uint16_t >( scene ) );
  player.refreshEventConditions();

  auto& server = Common::Service< World::WorldServer >::ref();
  server.queueForPlayer( player.getCharacterId(), pPacket );

  return true;
}


Sapphire::Event::EventHandlerPtr EventMgr::bootstrapSceneEvent( Entity::Player& player, uint32_t eventId )
{
  auto pEvent = player.getEvent( eventId );
  if( !pEvent )
  {
    Logger::error( "Could not find event #{0}, event has not been started!", eventId );
    return nullptr;
  }

  return pEvent;
}

void EventMgr::sendEventNotice( Entity::Player& player, uint32_t questId, int8_t noticeId, uint8_t numOfArgs,
                                uint32_t var1, uint32_t var2 )
{
  std::vector< uint32_t > args;
  if( numOfArgs >= 1 )
    args.push_back( var1 );
  if( numOfArgs >= 2 )
    args.push_back( var2 );
  sendNotice( player, questId, noticeId, std::move( args ) );
}

void EventMgr::sendNotice( Entity::Player& player, uint32_t questId, int8_t noticeId, std::vector< uint32_t > args )
{
  const bool quest = ( questId >> 16 ) == Event::EventHandler::EventHandlerType::Quest;
  if( quest )
  {
    // Older quest scripts use two placeholder zeros for a plain check-off.
    if( args.size() == 2 && !args[ 0 ] && !args[ 1 ] )
      args.clear();
    const auto id = static_cast< uint16_t >( questId );
    auto slot = player.getQuestIndex( id );
    if( slot >= 0 )
      player.getQuestNotices( slot ).reported( id, noticeId, args.size() < 2 || args[ 0 ] >= args[ 1 ] );
  }

  FFXIVPacketBasePtr pPacket = nullptr;
  size_t paramCount = args.size();

  assert( paramCount <= 32 );

  if( quest && paramCount == 2 )
    pPacket = makeQuestCountPacket( player, questId, noticeId, args[ 0 ], args[ 1 ] );
  else if( paramCount <= 2 )
    pPacket = std::move( std::make_shared< EventNotice2Packet >( player, questId, noticeId, args ) );
  else if( paramCount <= 4 )
    pPacket = std::move( std::make_shared< EventNotice4Packet >( player, questId, noticeId, args ) );
  else if( paramCount <= 8 )
    pPacket = std::move( std::make_shared< EventNotice8Packet >( player, questId, noticeId, args ) );
  else if( paramCount <= 16 )
    pPacket = std::move( std::make_shared< EventNotice16Packet >( player, questId, noticeId, args ) );
  else if( paramCount <= 32 )
    pPacket = std::move( std::make_shared< EventNotice32Packet >( player, questId, noticeId, args ) );

  if( !pPacket )
  {
    Logger::error( "EventMgr::sendNotice failed to build packet for paramCount={}", paramCount );
    return;
  }

  auto& server = Common::Service< World::WorldServer >::ref();
  server.queueForPlayer( player.getCharacterId(), pPacket );
}
