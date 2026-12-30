#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Mother of Exiles
class GaiUse203 : public ScriptAPI::QuestRoute
{
public:
  GaiUse203() : QuestRoute( 66883 )
  {
    step( 0, Trigger::Talk, 1008597, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1008600, { dialogue( 2 ) } );
    step( 2, Trigger::Range, 4663959, { dialogue( 4, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 3, Trigger::Talk, 1008604, { dialogue( 9, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 4, Trigger::Talk, 1008608, { dialogue( 13 ) } );
    step( 5, Trigger::Talk, 1001353, { dialogue( 16 ) } );
    step( 6, Trigger::Talk, 1001966, { prompt( 20 ), dialogue( 21 ) } ).count( Counter::AL, 2, 1 );
    step( 6, Trigger::Talk, 1001968, { prompt( 22 ), dialogue( 23 ) } ).count( Counter::AL, 2, 2 );
    step( 7, Trigger::Talk, 1001353, { dialogue( 27 ) } );
    step( 8, Trigger::Talk, 1008608, { dialogue( 31 ), dialogue( 32, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( SeqFinish, Trigger::Talk, 1008616, { dialogue( 36, HIDE_HOTBAR | CONDITION_CUTSCENE ), rewards( 37 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse203 );
