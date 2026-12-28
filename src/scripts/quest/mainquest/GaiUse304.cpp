#include "quest/QuestRoute.h"

using namespace Sapphire;

// Reap the Whirlwind
class GaiUse304 : public ScriptAPI::QuestRoute
{
public:
  GaiUse304() : QuestRoute( 66981 )
  {
    step( 0, Trigger::Talk, 1004576, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1001657, { dialogue( 2 ) } ).restoreView();
    step( 2, Trigger::Talk, 1009056, { dialogue( 5, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 3, Trigger::Talk, 1009175, { dialogue( 8 ) } );
    step( SeqFinish, Trigger::Talk, 1004576, { rewards( 9 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse304 );
