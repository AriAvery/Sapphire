#include "quest/QuestRoute.h"

using namespace Sapphire;

// Defenders for Ishgard
class GaiUse602 : public ScriptAPI::QuestRoute
{
public:
  GaiUse602() : QuestRoute( 65907 )
  {
    step( 0, Trigger::Talk, 1010930, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1010931, { dialogue( 2, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
    step( 2, Trigger::Talk, 1010939, { dialogue( 5 ) } ).count( Counter::AL, 4, 1 );
    step( 2, Trigger::Talk, 1010940, { dialogue( 6 ) } ).count( Counter::AL, 4, 2 );
    step( 2, Trigger::Talk, 1010941, { dialogue( 7 ) } ).count( Counter::AL, 4, 3 );
    step( 2, Trigger::Talk, 1010942, { dialogue( 8 ) } ).count( Counter::AL, 4, 4 );
    step( SeqFinish, Trigger::Talk, 1010951, { rewards( 13 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse602 );
