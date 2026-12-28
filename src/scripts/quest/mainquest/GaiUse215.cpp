#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Gift of Eternity
class GaiUse215 : public ScriptAPI::QuestRoute
{
public:
  GaiUse215() : QuestRoute( 66895 )
  {
    step( 0, Trigger::Talk, 1006614, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Range, 4628666 ).count( Counter::AL, 2, 1 ).ambush( 1, { 4628675, 4628676 } );
    step( 1, Trigger::Range, 4628667 ).count( Counter::AL, 2, 2 ).ambush( 3, { 4628678, 4628679 } );
    step( 2, Trigger::Range, 4628668 ).count( Counter::AL, 2, 1 ).ambush( 1, { 4628680, 4628681, 4628682, 4628683 } );
    step( 2, Trigger::Range, 4628669 ).count( Counter::AL, 2, 2 ).ambush( 5, { 4628684, 4628685, 4628687, 4628688 } );
    step( 3, Trigger::Range, 4628672 ).ambush( 1, { 4628692, 4628693, 4628694 } );
    step( 4, Trigger::Talk, 1008706, { dialogue( 43 ), dialogue( 44, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
    step( SeqFinish, Trigger::Talk, 1008803, { rewards( 50 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse215 );
