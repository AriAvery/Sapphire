#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Parting Glass
class GaiUse615 : public ScriptAPI::QuestRoute
{
public:
  GaiUse615() : QuestRoute( 65963 )
  {
    step( 0, Trigger::Talk, 1001353, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1010997, { dialogue( 2, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 2, Trigger::Talk, 1010998, { dialogue( 7 ), dialogue( 8, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
    step( SeqFinish, Trigger::Talk, 1006384, { rewards( 10 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse615 );
