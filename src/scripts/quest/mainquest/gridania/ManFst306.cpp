#include "quest/QuestRoute.h"

using namespace Sapphire;

// Into the Beast's Maw
class ManFst306 : public ScriptAPI::QuestRoute
{
public:
  ManFst306() : QuestRoute( 66050 )
  {
    step( 0, Trigger::Talk, 1000590, { prompt( 0 ), dialogue( 1, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 1, Trigger::Talk, 1000393, { dialogue( 2 ) } );
    // Only the dungeon clear in dutyQuests.json advances this sequence.
    awaitDuty( 2 );
    step( 2, Trigger::Talk, 1000393, { dialogue( 3 ) } ).withoutProgress();
    step( 3, Trigger::Territory, 153, { dialogue( 4, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).restoreView();
    step( SeqFinish, Trigger::Talk, 1000590, { rewards( 5 ) } );
  }

  void onSequenceChanged( World::Quest& quest, Entity::Player& player ) override
  {
    if( quest.getSeq() == 2 )
      eventMgr().sendEventNotice( player, getId(), 0, 0 );
  }
};

EXPOSE_SCRIPT( ManFst306 );
