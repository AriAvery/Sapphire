#include "quest/QuestRoute.h"

using namespace Sapphire;

// In Flagrante Delicto
class GaiUse413 : public ScriptAPI::QuestRoute
{
public:
  GaiUse413() : QuestRoute( 65617 )
  {
    step( 0, Trigger::Talk, 1010034, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1010037 );
    step( 2, Trigger::Talk, 1010038, { dialogue( 14 ) } );
    step( 3, Trigger::Talk, 1009987, { dialogue( 28, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
    step( SeqFinish, Trigger::Talk, 1010147, { rewards( 30 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse413 );
