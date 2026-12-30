#include "quest/QuestRoute.h"

using namespace Sapphire;

// Come, but Not Gone
class GaiUse614 : public ScriptAPI::QuestRoute
{
public:
  GaiUse614() : QuestRoute( 65962 )
  {
    step( 0, Trigger::Talk, 1010992, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1001353, { dialogue( 6 ) } );
    step( 2, Trigger::Talk, 2005069, { dialogue( 8 ) } ).interact( 13 );
    step( 3, Trigger::Talk, 2005070, { dialogue( 12 ) } ).interact( 13 );
    step( 4, Trigger::Talk, 2005072, { dialogue( 15, HIDE_HOTBAR | CONDITION_CUTSCENE ), dialogue( 16, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).interact( 13 ).restoreView();
    step( SeqFinish, Trigger::Talk, 1001353, { prompt( 19 ), rewards( 20 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse614 );
