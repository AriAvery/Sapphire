#include "quest/QuestRoute.h"

using namespace Sapphire;

// Let Us Cling Together
class GaiUse419 : public ScriptAPI::QuestRoute
{
public:
  GaiUse419() : QuestRoute( 65625 )
  {
    step( 0, Trigger::Talk, 1010063, { prompt( 0 ), dialogue( 1 ) } );
    step( SeqFinish, Trigger::Talk, 1008969, { dialogue( 3, HIDE_HOTBAR | CONDITION_CUTSCENE ), rewards( 4 ), dialogue( 5, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
  }
};

EXPOSE_SCRIPT( GaiUse419 );
