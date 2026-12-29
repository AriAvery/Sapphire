#include "quest/QuestRoute.h"

using namespace Sapphire;

// Flowers for One
class GaiUse103 : public ScriptAPI::QuestRoute
{
public:
  GaiUse103() : QuestRoute( 66713 )
  {
    step( 0, Trigger::Talk, 1006355, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1006273, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1006309, { dialogue( 3 ) } ).count( Counter::AL, 2, 1 );
    step( 2, Trigger::Talk, 1006306, { dialogue( 4 ) } ).count( Counter::AL, 2, 2 );
    step( 3, Trigger::Talk, 1006305, { dialogue( 5 ) } );
    step( 4, Trigger::Range, 4500971 ).ambush( 1, { 4500980 } );
    step( 5, Trigger::Talk, 1007738, { dialogue( 10, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( SeqFinish, Trigger::Talk, 1007752, { rewards( 11 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse103 );
