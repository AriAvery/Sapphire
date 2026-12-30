#include "quest/QuestRoute.h"

using namespace Sapphire;

// Volunteer Dragonslayers
class GaiUse605 : public ScriptAPI::QuestRoute
{
public:
  GaiUse605() : QuestRoute( 65927 )
  {
    step( 0, Trigger::Talk, 1010896, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1010911, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1006530, { dialogue( 3 ) } );
    step( 3, Trigger::Talk, 1010954, { dialogue( 4 ) } );
    step( 4, Trigger::Talk, 1010955, { dialogue( 15 ) } ).count( Counter::AL, 4, 1 );
    step( 4, Trigger::Talk, 1010956, { dialogue( 16 ) } ).count( Counter::AL, 4, 2 );
    step( 4, Trigger::Talk, 1010957, { dialogue( 17 ) } ).count( Counter::AL, 4, 3 );
    step( 4, Trigger::Talk, 1010958, { dialogue( 18, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).count( Counter::AL, 4, 4 );
    step( SeqFinish, Trigger::Talk, 1010961, { rewards( 21 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse605 );
