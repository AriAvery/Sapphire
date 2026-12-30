#include "quest/QuestRoute.h"

using namespace Sapphire;

// Search and Seizure
class SubWil038 : public ScriptAPI::QuestRoute
{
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
    { 4187339, 2001456, 4086831, 1, 3, 4, &World::Quest::getUI8AL, &World::Quest::setUI8AL },
    { 4187340, 2001457, 4086832, 2, 6, 7, &World::Quest::getUI8BH, &World::Quest::setUI8BH },
    { 4187344, 2001458, 4086833, 3, 9, 10, &World::Quest::getUI8BL, &World::Quest::setUI8BL },
    { 4187347, 2001459, 4086834, 4, 12, 13, &World::Quest::getUI8CH, &World::Quest::setUI8CH },
  };

public:
  SubWil038() : QuestRoute( 65766 )
  {
    step( 0, Trigger::Talk, 1002014, { prompt( 0 ), dialogue( 90 ) } );
    for( const auto& site : sites )
      step( 1, Trigger::Talk, site.object )
        .interact( 31 )
        .count( Counter::AH, 4, site.bit )
        .collect( Counter::CL )
        .give( Counter::BH, 4 );
    step( 2, Trigger::Talk, 1003685, { prompt( 15 ), dialogue( 16 ) } ).give( Counter::BH, 1 );
    step( 3, Trigger::Talk, 1002014, { dialogue( 17 ) } ).give( Counter::BH, 1 );
    step( SeqFinish, Trigger::Talk, 1001353, { prompt( 18 ), rewards( 19 ) } );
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
        spawnEnemy( player, site.enemy, false, site.range );
        eventMgr().playQuestScene( player, getId(), site.lockedScene, HIDE_HOTBAR );
        return;
      }
    }
    QuestRoute::onTalk( quest, player, actorId );
  }
};

EXPOSE_SCRIPT( SubWil038 );
