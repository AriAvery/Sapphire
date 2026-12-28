#include "quest/QuestRoute.h"

using namespace Sapphire;

// Traitor in the Midst
class GaiUse401 : public ScriptAPI::QuestRoute
{
public:
  GaiUse401() : QuestRoute( 65588 )
  {
    step( 0, Trigger::Talk, 1008969, { prompt( 0 ), dialogue( 1 ) } ).restoreView();
    step( 1, Trigger::Talk, 1010078, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1009959, { dialogue( 4 ), dialogue( 6, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( SeqFinish, Trigger::Talk, 1008700, { rewards( 9, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
  }
};

EXPOSE_SCRIPT( GaiUse401 );
