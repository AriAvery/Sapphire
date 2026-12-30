#include "quest/QuestRoute.h"

using namespace Sapphire;

// An Uninvited Ascian
class GaiUse507 : public ScriptAPI::QuestRoute
{
public:
  GaiUse507() : QuestRoute( 65905 )
  {
    step( 0, Trigger::Talk, 1006646, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1010879, { dialogue( 2, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 2, Trigger::Territory, 351, { dialogue( 4, HIDE_HOTBAR | CONDITION_CUTSCENE ), dialogue( 5 ), dialogue( 6, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
    awaitDuty( 3 );
    step( 4, Trigger::Territory, 351, { dialogue( 12, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( SeqFinish, Trigger::Talk, 1011000, { rewards( 18 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse507 );
