#include "quest/QuestRoute.h"

using namespace Sapphire;

// Brave New Companions
class GaiUse319 : public ScriptAPI::QuestRoute
{
public:
  GaiUse319() : QuestRoute( 66996 )
  {
    step( 0, Trigger::Talk, 1006530, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1008997, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1009141, { prompt( 4 ), dialogue( 5 ) } ).count( Counter::AL, 8, 1 );
    step( 2, Trigger::Talk, 1009142, { prompt( 7 ), dialogue( 8 ) } ).count( Counter::AL, 8, 2 );
    step( 2, Trigger::Talk, 1009143, { prompt( 10 ), dialogue( 11 ) } ).count( Counter::AL, 8, 3 );
    step( 2, Trigger::Talk, 1009144, { prompt( 13 ), dialogue( 14 ) } ).count( Counter::AL, 8, 4 );
    step( 2, Trigger::Talk, 1009145, { prompt( 16 ), dialogue( 17 ) } ).count( Counter::AL, 8, 5 );
    step( 2, Trigger::Talk, 1009146, { prompt( 19 ), dialogue( 20 ) } ).count( Counter::AL, 8, 6 );
    step( 2, Trigger::Talk, 1009147, { prompt( 22 ), dialogue( 23 ) } ).count( Counter::AL, 8, 7 );
    step( 2, Trigger::Talk, 1009148, { prompt( 25 ), dialogue( 26 ) } ).count( Counter::AL, 8, 8 );
    step( 3, Trigger::Talk, 1009021, { dialogue( 29 ), dialogue( 30, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
    step( SeqFinish, Trigger::Talk, 1008969, { dialogue( 39, HIDE_HOTBAR | CONDITION_CUTSCENE ), rewards( 40 ), dialogue( 41, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
  }
};

EXPOSE_SCRIPT( GaiUse319 );
