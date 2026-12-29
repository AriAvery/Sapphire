#pragma once

#include <cstdint>
#include <string>
#include <map>
#include <memory>
#include <ForwardsZone.h>
#include "Notifications/Forwards.h"

namespace Sapphire::World::Manager
{

  class QuestMgr
  {
  public:
    QuestMgr() = default;

    /// Perform required actions for events
    void onActiveQuestChanged( const Notifications::ActiveQuestChanged& event );
    void onCompleteQuest( Entity::Player& player, uint16_t questId );

    void sendQuestTracker( Entity::Player& player );

    void sendQuestsInfo( Entity::Player& player );

    static bool giveQuestRewardItem( Entity::Player& player, uint32_t handler, const std::string& name );

    bool prepareQuestRewards( Entity::Player& player, uint16_t questId, uint32_t optionalChoice,
                              std::map< uint32_t, uint32_t >& items );

    bool giveQuestRewards( Entity::Player& player, uint16_t questId, uint32_t optionalChoice );

    uint16_t getItemIcon( uint32_t itemId );

    void trackEnemy( uint16_t questId, const Entity::BNpcPtr& pEnemy );
    void clearEnemies( uint32_t owner, uint16_t questId = 0 );

  private:
    static void sendDeliveryLevel( Entity::Player& player );

    std::multimap< uint32_t, std::pair< uint16_t, std::weak_ptr< Entity::BNpc > > > m_enemies;
  };

}
