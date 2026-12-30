#include "quest/QuestRoute.h"

using namespace Sapphire;

// Dreams of the Lost
class HeaVnb106 : public ScriptAPI::QuestRoute
{
public:
  HeaVnb106() : QuestRoute( 67697 )
  {
    step( 0, Trigger::Talk, 1016000, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1011935, { dialogue( 5 ), dialogue( 6, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 2, Trigger::Talk, 1012401, { dialogue( 7 ) } );
    step( SeqFinish, Trigger::Talk, 1016008, { rewards( 16 ) } );
  }
};

EXPOSE_SCRIPT( HeaVnb106 );
