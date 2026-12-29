#include "EventItemAction.h"
#include <Network/CommonActorControl.h>

#include <Exd/ExdData.h>
#include <Exd/Structs.h>

#include <Actor/Player.h>
#include <Territory/InstanceObjectCache.h>
#include <DatCategories/InstanceObjectParser.h>
#include <Util/UtilMath.h>

#include "Manager/EventMgr.h"
#include "Manager/PlayerMgr.h"

#include "Network/PacketWrappers/ActorControlPacket.h"
#include "Network/PacketWrappers/ActorControlTargetPacket.h"
#include "Script/ScriptMgr.h"
#include <Service.h>

#include <Common.h>


using namespace Sapphire;
using namespace Sapphire::Common;
using namespace Sapphire::World::Action;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::Network::ActorControl;

EventItemAction::EventItemAction( Sapphire::Entity::CharaPtr source, uint32_t eventItemId,
                                  std::shared_ptr< Excel::ExcelStruct< Excel::EventItem > > eventItemActionData,
                                  uint32_t requestId, uint64_t targetId ) : m_eventItemAction( std::move( eventItemActionData ) )
{
  m_id = eventItemId;
  m_eventItem = eventItemId;
  m_pSource = std::move( source );
  m_requestId = requestId;
  m_targetId = targetId;
  m_interruptType = Common::ActionInterruptType::None;
  m_actionKind = Common::ActionKind::ACTION_KIND_EVENT_ITEM;
  m_castType = Common::CastType::SingleTarget;
}

EventItemAction::EventItemAction( Sapphire::Entity::CharaPtr source, uint32_t eventItemId,
                                  std::shared_ptr< Excel::ExcelStruct< Excel::EventItem > > eventItemActionData,
                                  uint32_t requestId, Common::Vector3 pos, Common::CastType castType ) : m_eventItemAction( std::move( eventItemActionData ) )
{
  m_id = eventItemId;
  m_eventItem = eventItemId;
  m_pSource = std::move( source );
  m_requestId = requestId;
  m_pos = pos;
  m_interruptType = Common::ActionInterruptType::None;
  m_actionKind = Common::ActionKind::ACTION_KIND_EVENT_ITEM;
  m_castType = castType;
}

// Ground requests carry only coordinates. Bind the scene to the closest active
// item listener, using the same layout actor ID as a targeted item request.
static uint64_t groundItemActor( Entity::Player& player, uint32_t eventId, Common::Vector3 pos )
{
  if( ( eventId >> 16 ) != Event::EventHandler::Quest )
    return 0;
  const auto index = player.getQuestIndex( static_cast< uint16_t >( eventId ) );
  if( index < 0 )
    return 0;
  auto row = Common::Service< Data::ExdData >::ref().getRow< Excel::Quest >( eventId );
  if( !row )
    return 0;

  const auto sequence = player.getQuestByIndex( index ).getSeq();
  auto& objects = Common::Service< InstanceObjectCache >::ref();
  uint64_t actor = 0;
  // Match checkHitEobject's two-yalm effect and one-yalm quest object.
  float nearest = 3.f;
  for( const auto& listener : row->data().EventListener )
  {
    if( listener.Sequence != sequence || listener.Event != Event::EventHandler::Item )
      continue;
    auto object = objects.getEObjByBaseId( player.getTerritoryTypeId(), listener.Listener );
    if( !object )
      continue;
    const auto& point = object->header.Transformation.Translation;
    const auto distance = Common::Util::distance( pos, Common::Vector3{ point.x, point.y, point.z } );
    if( distance < nearest )
    {
      nearest = distance;
      actor = ( 1ULL << 32 ) | object->header.InstanceID;
    }
  }
  return actor;
}

bool EventItemAction::init()
{
  if( !m_eventItemAction )
    return false;
  auto& exdData = Common::Service< Data::ExdData >::ref();
  auto actionInfoPtr = exdData.getRow< Excel::Action >( m_eventItemAction->data().Action );
  if( !actionInfoPtr )
    return false;

  m_castTimeMs = static_cast< uint32_t >( m_eventItemAction->data().CastTime * 1000 );
  constexpr uint8_t EventItemGroup = 64;
  m_recastTimeMs = 5000;
  m_cooldownGroup = EventItemGroup;
  m_id = m_eventItemAction->data().Action;
  return true;
}

void EventItemAction::execute()
{
  Sapphire::Entity::PlayerPtr pPlayer = m_pSource->getAsPlayer();
  if( !pPlayer )
    return;

  // Event items use Action::start but finish through their own script callbacks.
  if( hasCastTime() && pPlayer->getCurrentAction().get() == this )
  {
    pPlayer->setLastActionTick( 0 );
    pPlayer->removeCondition( Common::PlayerCondition::Casting );
  }

  Manager::PlayerMgr::sendDebug( *pPlayer, "EventItemAction type {0} execute called.", m_eventItemAction->data().Action );
  auto& scriptMgr = Common::Service< Scripting::ScriptMgr >::ref();
  auto& eventMgr = Common::Service< World::Manager::EventMgr >::ref();

  switch( m_castType )
  {
    case Common::CastType::SingleTarget:
    {
      eventMgr.eventStart( *pPlayer, m_targetId, m_eventItemAction->data().EventHandler, Event::EventHandler::ActionResult, 0, 0 );
      scriptMgr.onEventItem( *pPlayer, m_eventItem, m_eventItemAction->data().EventHandler, m_targetId );
      eventMgr.checkEvent( *pPlayer, m_eventItemAction->data().EventHandler );
      break;
    }

    case Common::CastType::Circle:
    {
      const auto actor = groundItemActor( *pPlayer, m_eventItemAction->data().EventHandler, m_pos );
      eventMgr.eventStart( *pPlayer, actor, m_eventItemAction->data().EventHandler, Event::EventHandler::ActionResult, 0, 0 );
      scriptMgr.onEventGroundItem( *pPlayer, m_eventItem, m_eventItemAction->data().EventHandler, m_pos );
      eventMgr.checkEvent( *pPlayer, m_eventItemAction->data().EventHandler );
      break;
    }
    default:
      break;
  }
  
}

void EventItemAction::onStart()
{
  m_startTime = Common::Util::getTimeMs();
}
