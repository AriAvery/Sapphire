#include "quest/QuestRoute.h"

using namespace Sapphire;

// What Little Gods Are Made Of
class GaiUse312 : public ScriptAPI::QuestRoute
{
public:
  GaiUse312() : QuestRoute( 66989 )
  {
    step( 0, Trigger::Talk, 1009097, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1000460, { prompt( 8 ) } ).travel( 205, 3877982, true );
    step( 1, Trigger::Talk, 1003027, { dialogue( 2, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 2, Trigger::Talk, 1009096, { dialogue( 9 ) } );
    step( SeqFinish, Trigger::Talk, 1008969, { rewards( 13 ), dialogue( 14, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
  }
};

EXPOSE_SCRIPT( GaiUse312 );
