#include "quest/QuestRoute.h"

using namespace Sapphire;

// A Final Temptation
class GaiUse202 : public ScriptAPI::QuestRoute
{
public:
  GaiUse202() : QuestRoute( 66882 )
  {
    step( 0, Trigger::Talk, 1008597, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1002058, { dialogue( 3, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 2, Trigger::Talk, 2003561 ).interact( 28 ).ambush( 1, { 4620255, 4620256, 4620257, 4620258 } );
    step( 3, Trigger::Talk, 1008598, { dialogue( 11 ) } );
    step( SeqFinish, Trigger::Talk, 1002058, { rewards( 14 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse202 );
