#include "quest/QuestRoute.h"

using namespace Sapphire;

// Systematic Exploration
class HeaVna702 : public ScriptAPI::QuestRoute
{
public:
  HeaVna702() : QuestRoute( 67200 )
  {
    step( 0, Trigger::Talk, 1012792, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2006236, { dialogue( 8 ) } ).interact( 50 ).count( Counter::AL, 3, 1 );
    step( 1, Trigger::Talk, 2006237, { dialogue( 10 ) } ).interact( 50 ).count( Counter::AL, 3, 2 );
    step( 1, Trigger::Talk, 2006238, { dialogue( 12 ) } ).interact( 50 ).count( Counter::AL, 3, 3 );
    step( 2, Trigger::Talk, 1014675, { dialogue( 18 ) } );
    step( 3, Trigger::Talk, 2005565, { dialogue( 24, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).interact( 50 ).travel( 402, 5932751 );
    step( SeqFinish, Trigger::Talk, 1014675, { dialogue( 30 ), dialogue( 31, HIDE_HOTBAR | CONDITION_CUTSCENE ), rewards( 32 ) } );
  }
};

EXPOSE_SCRIPT( HeaVna702 );
