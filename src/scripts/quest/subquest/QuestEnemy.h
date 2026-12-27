#pragma once

#include <Actor/BNpc.h>
#include <Actor/Player.h>
#include <Event/EventHandler.h>
#include <Territory/Territory.h>

namespace Sapphire::ScriptAPI
{
  // Bind the initiating player and this exact event before pushActor. The
  // territory's player map and other concurrent events are not authoritative
  // for a quest callback, particularly while entering a trigger range.
  inline Entity::BNpcPtr makeQuestEnemy( Territory& zone, Entity::Player& player, uint32_t quest,
                                         uint32_t layout, uint32_t trigger = 0 )
  {
    auto enemy = zone.createBNpcFromLayoutIdNoPush( layout, 0, Common::BNpcType::Enemy );
    if( !enemy )
      return nullptr;

    enemy->setQuestOwner( player );
    enemy->setDirectorId( quest );
    if( auto event = player.getEvent( quest ) )
    {
      const auto source = event->getEventType() == Event::EventHandler::WithinRange ?
        event->getEventParam() : static_cast< uint32_t >( event->getActorId() );
      if( source && source != player.getId() )
        trigger = source;
    }
    enemy->setQuestTriggerId( trigger );
    return enemy;
  }
}
