#pragma once

#include "../subquest/GuardedObjective.h"

namespace Sapphire::ScriptAPI
{
  // Scene callbacks may arrive after an abandon, retry or sequence change.
  class TrainingQuest : public GuardedObjective
  {
  public:
    using GuardedObjective::GuardedObjective;

  protected:
    void advance( World::Quest& quest, Entity::Player& player, uint16_t scene, uint8_t next,
                  uint8_t items = 0, bool trade = false )
    {
      eventMgr().playQuestScene( player, getId(), scene, HIDE_HOTBAR,
        [ seq = quest.getSeq(), next, items, trade ]( World::Quest& quest, Entity::Player&, const Event::SceneResult& result )
        {
          if( quest.getSeq() != seq || result.errorCode != Common::EVENT_SCENE_SUCCESS || ( trade && !confirmed( result ) ) )
            return;
          quest.setUI8AL( 0 );
          quest.setUI8BH( items );
          quest.setSeq( next );
        } );
    }

    void challenge( World::Quest& quest, Entity::Player& player, uint16_t scene, uint16_t battle )
    {
      eventMgr().playQuestScene( player, getId(), scene, HIDE_HOTBAR,
        [ this, seq = quest.getSeq(), battle ]( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result )
        {
          if( quest.getSeq() == seq && confirmed( result ) )
          {
            teriMgr().createAndJoinQuestBattle( player, getId(), battle );
          }
        } );
    }

    void ambush( World::Quest& quest, Entity::Player& player, uint16_t scene, uint32_t layout )
    {
      eventMgr().playQuestScene( player, getId(), scene, NONE,
        [ this, seq = quest.getSeq(), layout ]( World::Quest& quest, Entity::Player& player, const Event::SceneResult& result )
        {
          if( quest.getSeq() == seq && result.errorCode == Common::EVENT_SCENE_SUCCESS )
            spawnEnemy( player, layout );
        } );
    }
  };
}
