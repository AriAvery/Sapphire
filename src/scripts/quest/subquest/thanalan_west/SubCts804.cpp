#include "quest/QuestRoute.h"

using namespace Sapphire;

// Where the Heart Is (The Goblet)
class SubCts804 : public ScriptAPI::QuestRoute
{
public:
  SubCts804() : QuestRoute( 66749 )
  {
    step( 0, Trigger::Talk, 1002001, { prompt( 0 ), dialogue( 1 ) } );
    step( 0, Trigger::Talk, 1005880, { dialogue( 7 ) } ).withoutProgress();
    step( 1, Trigger::Talk, 1005531, { dialogue( 2 ) } );
    step( 1, Trigger::Talk, 1005880, { dialogue( 7 ) } ).withoutProgress();
    step( 2, Trigger::Territory, 341, { dialogue( 3, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 2, Trigger::Talk, 1005531, { dialogue( 4 ) } ).withoutProgress();
    step( 3, Trigger::Talk, 1005880, { dialogue( 5 ) } );
    step( SeqFinish, Trigger::Talk, 1005880, { dialogue( 7 ) } ).withoutProgress();
    step( SeqFinish, Trigger::Talk, 1002001, { rewards( 6 ) } );
  }

  void onTalk( World::Quest& quest, Entity::Player& player, uint64_t actorId ) override
  {
    // A login inside the ward can miss the territory event. Reaching the
    // recruit satisfies the visit, but his dialogue must still finish.
    if( quest.getSeq() == 2 && actorId == 1005880 && player.getTerritoryTypeId() == 341 )
      quest.setSeq( 3 );
    QuestRoute::onTalk( quest, player, actorId );
  }
};

EXPOSE_SCRIPT( SubCts804 );
