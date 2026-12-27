#include <Network/PacketContainer.h>
#include <Exd/ExdData.h>

#include <utility>

#include "Actor/Player.h"

#include "Territory/Territory.h"
#include "Territory/InstanceContent.h"
#include "Manager/TerritoryMgr.h"
#include "xiv_offline/OfflineMode.h"
#include "xiv_offline/PalaceItems.h"
#include <Util/Util.h>

#include "Action/EventAction.h"
#include "WorldServer.h"
#include "Service.h"
#include <Network/Util/PacketUtil.h>

using namespace Sapphire;
using namespace Sapphire::Common;
using namespace Sapphire::Entity;
using namespace Sapphire::Network::Packets;
using namespace Sapphire::Network::Packets::WorldPackets::Server;
using namespace Sapphire::World::Manager;

void Player::addEvent( Event::EventHandlerPtr pEvent )
{
  m_eventHandlerMap[ pEvent->getId() ] = pEvent;
}

std::map< uint32_t, Event::EventHandlerPtr >& Player::getEventListRef()
{
  return m_eventHandlerMap;
}

Event::EventHandlerPtr Player::getEvent( uint32_t eventId ) const
{
  auto it = m_eventHandlerMap.find( eventId );
  if( it != m_eventHandlerMap.end() )
    return it->second;

  return nullptr;
}

size_t Player::getEventCount()
{
  return m_eventHandlerMap.size();
}

void Player::removeEvent( uint32_t eventId )
{
  auto it = m_eventHandlerMap.find( eventId );
  if( it != m_eventHandlerMap.end() )
  {
    m_eventHandlerMap.erase( it );
  }
}

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

void Player::onDeath()
{
  Service< World::WorldServer >::ref().playerEvents().died.publish( { *this } );
}

// TODO: slightly ugly here and way too static. Needs too be done properly
void Player::onTick()
{
  Chara::onTick();
  // add 3 seconds to total play time
  m_playTime += 3;

  if( !isAlive() || !isLoadingComplete() )
    return;

  bool sendUpdate = performResting();

  if( sendUpdate )
    Network::Util::Packet::sendRestingUpdate( *this );
}

bool Player::performResting()
{
  bool sendUpdate = false;
  auto addHp = static_cast< uint32_t >( static_cast< float >( getMaxHp() ) * 0.1f + 1 );
  auto addMp = static_cast< uint32_t >( static_cast< float >( getMaxMp() ) * 0.06f + 1 );
  uint32_t addTp = 100;

  if( isInCombat() || !m_actorIdTohateSlotMap.empty() )
  {
    addHp = static_cast< uint32_t >( static_cast< float >( getMaxHp() ) * 0.01f + 1 );
    addMp = static_cast< uint32_t >( static_cast< float >( getMaxMp() ) * 0.02f + 1 );
    addTp = 60;
  }

  if( hasModifier( Common::ParamModifier::MpRestRegenSuppressed ) )
  {
    addMp = 0;
  }
  else if( hasModifier( Common::ParamModifier::MpRestRegenPercent ) )
  {
    auto regenMultiplier = getModifier( Common::ParamModifier::MpRestRegenPercent );
    if( regenMultiplier <= 0.0f )
    {
      addMp = 0;
    }
    else
    {
      //using combat regen as a base because i dont know how fast out of combat regen actually was and this seems reasonable
      float adjustedAddMp = static_cast< float >( addMp ) + 
      ( static_cast< float >( static_cast< uint32_t >( static_cast< float >( getMaxMp() ) * 0.02f + 1 ) ) * ( regenMultiplier - 1.0f ) );

      if( adjustedAddMp <= 0.0f )
        addMp = 0;
      else
        addMp = static_cast< uint32_t >( adjustedAddMp );
    }
  }

  bool pox = false;
  if( getTerritoryTypeId() == 561 && isOfflineSession() )
  {
    auto zone = Service< TerritoryMgr >::ref().getTerritoryByGuId( getTerritoryId() );
    auto floor = zone ? zone->getAsInstanceContent() : nullptr;
    pox = floor && floor->getInstanceContentId() == 60001 && floor->getState() == DutyInProgress &&
          floor->isPlayerBound( getId() ) && floor->getCustomVar( World::Palace::PoxUntil ) > Common::Util::getTimeMs();
  }
  if( !pox && m_hp < getMaxHp() )
  {
    const auto recovery = getModifier( Common::ParamModifier::MissingHpRegen );
    if( recovery > 0 )
      addHp += static_cast< uint32_t >( ( getMaxHp() - m_hp ) * recovery / 100.f );

    if( m_hp + addHp < getMaxHp() )
      m_hp += addHp;
    else
      m_hp = getMaxHp();

    sendUpdate = true;
  }

  if( m_mp < getMaxMp() )
  {
    if( m_mp + addMp < getMaxMp() )
      m_mp += addMp;
    else
      m_mp = getMaxMp();

    sendUpdate = true;
  }

  if( m_tp < 1000 )
  {
    if( m_tp + addTp < 1000 )
      m_tp += addTp;
    else
      m_tp = 1000;

    sendUpdate = true;
  }
  return sendUpdate;
}
