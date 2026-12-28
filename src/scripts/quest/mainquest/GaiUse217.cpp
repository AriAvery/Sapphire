#include "quest/QuestRoute.h"

using namespace Sapphire;

// Lord of the Whorl
class GaiUse217 : public ScriptAPI::QuestRoute
{
public:
  GaiUse217() : QuestRoute( 66897 )
  {
    step( 0, Trigger::Talk, 1008693, { prompt( 0 ), dialogue( 1 ) } );
    awaitDuty( 1 );
    step( SeqFinish, Trigger::Talk, 1001029, { prompt( 17 ) } ).travel( 198, 4628787, true );
    step( SeqFinish, Trigger::Talk, 1002694, { dialogue( 14, HIDE_HOTBAR | CONDITION_CUTSCENE ), rewards( 15 ) } ).restoreView();
  }
};

EXPOSE_SCRIPT( GaiUse217 );
