#include "quest/QuestRoute.h"

using namespace Sapphire;

// Getting Your Bearings
class SubWil036 : public ScriptAPI::QuestRoute
{
  // The client tracks each guard separately from the three search results.
  struct Site
  {
    uint32_t range;
    uint32_t object;
    uint32_t enemy;
    uint8_t bit;
    uint16_t popScene;
    uint16_t lockedScene;
    uint8_t ( World::Quest::*defeated )();
    void ( World::Quest::*setDefeated )( uint8_t );

    bool guarded( World::Quest& quest ) const
    {
      return quest.getSeq() == 1 && !quest.getBitFlag8( bit ) && !( quest.*defeated )();
    }
  };

  static constexpr Site sites[] = {
    { 4084925, 2001276, 3923955, 1, 2, 3, &World::Quest::getUI8AL, &World::Quest::setUI8AL },
    { 4084894, 2001356, 3949791, 2, 5, 6, &World::Quest::getUI8BH, &World::Quest::setUI8BH },
    { 4084766, 2001357, 3949797, 3, 8, 9, &World::Quest::getUI8BL, &World::Quest::setUI8BL },
  };

public:
  SubWil036() : QuestRoute( 65764 )
  {
    step( 0, Trigger::Talk, 1002030, { prompt( 0 ), dialogue( 1 ) } );
    for( const auto& site : sites )
      step( 1, Trigger::Talk, site.object )
        .interact( 1 )
        .count( Counter::AH, 3, site.bit )
        .collect( Counter::CH )
        .give( Counter::BH, 3 );
    step( SeqFinish, Trigger::Talk, 1002044, { prompt( 11 ), rewards( 12 ) } );
  }

  void onWithinRange( World::Quest& quest, Entity::Player& player, uint32_t eventId, uint32_t range,
                      float x, float y, float z ) override
  {
    for( const auto& site : sites )
    {
      if( site.range == range && site.guarded( quest ) )
      {
        spawnEnemy( player, site.enemy, false, range );
        eventMgr().playQuestScene( player, getId(), site.popScene, HIDE_HOTBAR );
        return;
      }
    }
  }

  void onBNpcKill( World::Quest& quest, Entity::BNpc& enemy, Entity::Player& player ) override
  {
    if( enemy.getTriggerOwnerId() != player.getId() )
      return;

    for( const auto& site : sites )
    {
      if( site.enemy == enemy.getLayoutId() && site.guarded( quest ) )
      {
        ( quest.*site.setDefeated )( 1 );
        return;
      }
    }
  }

  void onTalk( World::Quest& quest, Entity::Player& player, uint64_t actorId ) override
  {
    for( const auto& site : sites )
    {
      if( site.object == actorId && site.guarded( quest ) )
      {
        eventMgr().playQuestScene( player, getId(), site.lockedScene, HIDE_HOTBAR );
        return;
      }
    }
    QuestRoute::onTalk( quest, player, actorId );
  }
};

EXPOSE_SCRIPT( SubWil036 );
