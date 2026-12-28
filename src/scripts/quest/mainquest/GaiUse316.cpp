#include "quest/QuestRoute.h"

using namespace Sapphire;

// Recruiting the Realm
class GaiUse316 : public ScriptAPI::QuestRoute
{
public:
  GaiUse316() : QuestRoute( 66993 )
  {
    step( 0, Trigger::Talk, 1009021, { prompt( 0 ), dialogue( 1 ) } ).restoreView();
    step( 1, Trigger::Talk, 1009128, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1009133, { dialogue( 3 ) } ).count( Counter::AL, 5, 1 );
    step( 2, Trigger::Talk, 1003282, { dialogue( 4 ) } ).count( Counter::AL, 5, 2 );
    step( 2, Trigger::Talk, 1000915, { dialogue( 6 ) } ).count( Counter::AL, 5, 3 );
    step( 2, Trigger::Talk, 1000918, { dialogue( 8 ) } ).count( Counter::AL, 5, 4 );
    step( 2, Trigger::Talk, 1001000, { dialogue( 10 ) } ).count( Counter::AL, 5, 5 );
    step( 3, Trigger::Talk, 1009129, { dialogue( 12 ) } );
    step( 4, Trigger::Talk, 1009130, { dialogue( 13 ) } );
    step( 5, Trigger::Talk, 1009138, { dialogue( 14 ) } ).count( Counter::AL, 4, 1 );
    step( 5, Trigger::Talk, 1009139, { dialogue( 15 ) } ).count( Counter::AL, 4, 2 );
    step( 5, Trigger::Talk, 1000248, { dialogue( 17 ) } ).count( Counter::AL, 4, 3 );
    step( 5, Trigger::Talk, 1006263, { dialogue( 19 ) } ).count( Counter::AL, 4, 4 );
    step( 6, Trigger::Talk, 1009131, { dialogue( 22 ) } );
    step( 7, Trigger::Talk, 1009132, { dialogue( 25 ) } );
    step( 8, Trigger::Talk, 1009135, { dialogue( 26 ) } ).count( Counter::AL, 5, 1 );
    step( 8, Trigger::Talk, 1009136, { dialogue( 27 ) } ).count( Counter::AL, 5, 2 );
    step( 8, Trigger::Talk, 1001679, { dialogue( 29 ) } ).count( Counter::AL, 5, 3 );
    step( 8, Trigger::Talk, 1001657, { dialogue( 31 ) } ).count( Counter::AL, 5, 4 );
    step( 8, Trigger::Talk, 1001691, { dialogue( 33 ) } ).count( Counter::AL, 5, 5 );
    step( 9, Trigger::Talk, 1009132, { dialogue( 35 ), dialogue( 36, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( SeqFinish, Trigger::Talk, 1009021, { rewards( 38 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse316 );
