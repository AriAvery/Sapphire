#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Reason Roaille
class GaiUse418 : public ScriptAPI::QuestRoute
{
public:
  GaiUse418() : QuestRoute( 65624 )
  {
    step( 0, Trigger::Talk, 1008969, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1010045, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1010533, { dialogue( 5 ) } );
    step( 3, Trigger::Talk, 1010046, { prompt( 6 ) } ).challenge( 101 );
    step( SeqFinish, Trigger::Talk, 1010063, { rewards( 11 ), dialogue( 12, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
  }
};

EXPOSE_SCRIPT( GaiUse418 );
