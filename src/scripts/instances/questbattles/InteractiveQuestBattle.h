#pragma once

#include "TimelineQuestBattle.h"
#include <Actor/EventObject.h>
#include <Manager/EventMgr.h>
#include <Service.h>
#include <Util/UtilMath.h>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

namespace Sapphire::ScriptAPI
{
  class InteractiveQuestBattle : public TimelineQuestBattle
  {
  public:
    struct Objective
    {
      uint32_t base;
      uint32_t layout;
      uint32_t action;
      Common::Vector3 pos;
    };

    InteractiveQuestBattle( uint32_t battle, const std::string& timeline, Common::Vector3 start,
                            uint8_t sequence, uint8_t next, std::initializer_list< Objective > objectives ) :
      TimelineQuestBattle( battle, timeline, start, sequence, next ),
      m_objectives( objectives )
    {
    }

    void onInit( QuestBattle& instance ) override
    {
      TimelineQuestBattle::onInit( instance );

      for( std::size_t i = 0; i < m_objectives.size(); ++i )
      {
        const auto index = static_cast< uint32_t >( i );
        const auto& objective = m_objectives[ i ];
        const auto action = objective.action;

        auto eobj = instance.addEObj( "Objective" + std::to_string( index + 1 ), objective.base, 0,
                                      objective.layout, 4, objective.pos, 1.f, 0.f, 1 );
        if( !eobj )
          continue;

        eobj->setOnTalkHandler( [ index, action ]( Entity::Player& player, Entity::EventObjectPtr object,
                                                   TerritoryPtr area, uint64_t ) {
          auto duty = area->getAsQuestBattle();
          if( !canInteract( duty, player, object, index ) || player.getCurrentAction() )
            return;

          std::weak_ptr< QuestBattle > owner = duty;
          std::weak_ptr< Entity::EventObject > objectRef = object;
          Common::Service< World::Manager::EventMgr >::ref().eventActionStart(
            player, duty->getDirectorId(), action,
            [ owner, objectRef, index ]( Entity::Player& user, uint32_t, uint64_t ) {
              auto battle = owner.lock();
              auto target = objectRef.lock();
              if( !canInteract( battle, user, target, index ) )
                return;

              target->setHidden( true );
              battle->setSequence( static_cast< uint8_t >( index + 3 ) );
            }, nullptr, 0 );
        } );
      }
    }

  private:
    static bool canInteract( const QuestBattlePtr& duty, Entity::Player& player,
                             const Entity::EventObjectPtr& object, uint32_t index )
    {
      return duty && object && duty->getState() == Event::Director::DutyInProgress &&
             duty->getPlayerPtr().get() == &player && player.isAlive() &&
             player.getTerritoryId() == duty->getGuId() && duty->getSequence() == index + 2 &&
             !object->getPermissionInvisibility() &&
             Common::Util::distance( player.getPos(), object->getPos() ) <= 5.f;
    }

    const std::vector< Objective > m_objectives;
  };
}
