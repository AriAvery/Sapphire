#include "quest/QuestRoute.h"

using namespace Sapphire;

// Aether on Demand
class GaiUse505 : public ScriptAPI::QuestRoute
{
public:
  GaiUse505() : QuestRoute( 65903 )
  {
    step( 0, Trigger::Talk, 1010858, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1010890, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1010860, { dialogue( 9, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
    step( 3, Trigger::Talk, 1010858, { dialogue( 16 ), dialogue( 17, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 4, Trigger::Talk, 1010861, { dialogue( 24 ) } ).restoreView();
    step( 5, Trigger::Talk, 2004584 ).interact( 1 ).count( Counter::AL, 4, 1 );
    step( 5, Trigger::Talk, 2004585 ).interact( 1 ).count( Counter::AL, 4, 2 );
    step( 5, Trigger::Talk, 2004586 ).interact( 1 ).count( Counter::AL, 4, 3 );
    step( 5, Trigger::Talk, 2004587 ).interact( 1 ).count( Counter::AL, 4, 4 );
    step( SeqFinish, Trigger::Talk, 1006646, { prompt( 47 ), rewards( 48 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse505 );
