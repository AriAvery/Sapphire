#include "quest/QuestRoute.h"

using namespace Sapphire;

// Picking Up the Sledge
class GaiUse314 : public ScriptAPI::QuestRoute
{
public:
  GaiUse314() : QuestRoute( 66991 )
  {
    step( 0, Trigger::Talk, 1006530, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1009058, { dialogue( 2 ), dialogue( 3, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 2, Trigger::Talk, 1000997, { dialogue( 5 ) } );
    step( 3, Trigger::Emote, 1009061, { dialogue( 9 ) } ).when( 12 );
    step( 4, Trigger::Talk, 2004145 ).interact( 1 );
    step( 5, Trigger::Talk, 1008974, { prompt( 22 ), dialogue( 23 ) } );
    step( 6, Trigger::Say, 2004149, { dialogue( 28 ), dialogue( 29, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 7, Trigger::Range, 4867472 ).ambush( 1, { 4867473 } );
    step( 8, Trigger::Talk, 1009060, { dialogue( 33 ) } );
    step( SeqFinish, Trigger::Talk, 1009058, { rewards( 37 ) } );
  }

  // The 3.3 client filters the spoken phrase and only reports sayId 0 for the
  // correct line. The step has no condition, so without this any phrase would
  // advance sequence 6.
  void onSay( World::Quest& quest, Entity::Player& player, uint64_t actorId, uint32_t sayId ) override
  {
    if( sayId != 0 )
      return;
    QuestRoute::onSay( quest, player, actorId, sayId );
  }
};

EXPOSE_SCRIPT( GaiUse314 );
