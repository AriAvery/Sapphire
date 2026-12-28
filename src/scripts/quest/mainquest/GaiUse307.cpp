#include "quest/QuestRoute.h"

using namespace Sapphire;

// Lord of Levin
class GaiUse307 : public ScriptAPI::QuestRoute
{
public:
  GaiUse307() : QuestRoute( 66984 )
  {
    step( 0, Trigger::Talk, 1008579, { prompt( 0 ), dialogue( 1 ) } ).restoreView();
    step( 1, Trigger::Talk, 1000168, { dialogue( 3 ) } );
    step( 2, Trigger::Talk, 1000460, { prompt( 13 ) } ).travel( 205, 3877982, true );
    step( 2, Trigger::Talk, 1003027, { dialogue( 6, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( SeqFinish, Trigger::Talk, 1009097, { rewards( 14 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse307 );
