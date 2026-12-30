#include "quest/QuestRoute.h"

using namespace Sapphire;

// Good Intentions
class GaiUse501 : public ScriptAPI::QuestRoute
{
public:
  GaiUse501() : QuestRoute( 65899 )
  {
    step( 0, Trigger::Talk, 1008969, { prompt( 0 ), dialogue( 1, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 1, Trigger::Talk, 1010844, { dialogue( 3, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( SeqFinish, Trigger::Talk, 1010845, { rewards( 6 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse501 );
