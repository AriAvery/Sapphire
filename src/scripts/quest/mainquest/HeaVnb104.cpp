#include "quest/QuestRoute.h"

using namespace Sapphire;

// In the Eye of the Beholder
class HeaVnb104 : public ScriptAPI::QuestRoute
{
public:
  HeaVnb104() : QuestRoute( 67695 )
  {
    step( 0, Trigger::Talk, 1015992, { prompt( 0 ), dialogue( 1 ) } ).travel( 463, 6080829 );
    step( 1, Trigger::Territory, 463, { dialogue( 4, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).travel( 399, 5865436 );
    step( 2, Trigger::Talk, 1012405, { dialogue( 5 ) } ).give( Counter::BH, 1 );
    step( 3, Trigger::Talk, 1011916, { prompt( 9 ), dialogue( 10 ) } ).count( Counter::AL, 3, 1 );
    step( 3, Trigger::Talk, 1011917, { prompt( 12 ), dialogue( 13 ) } ).count( Counter::AL, 3, 2 );
    step( 3, Trigger::Talk, 1011922, { prompt( 15 ), dialogue( 16 ) } ).count( Counter::AL, 3, 3 );
    step( 4, Trigger::Talk, 1015994, { dialogue( 22 ) } );
    step( SeqFinish, Trigger::Talk, 2006610, { rewards( 30 ) } ).interact( 12 );
  }
};

EXPOSE_SCRIPT( HeaVnb104 );
