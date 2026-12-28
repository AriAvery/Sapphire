#include "quest/QuestRoute.h"

using namespace Sapphire;

// It's Definitely Pirates
class SubCts107 : public ScriptAPI::QuestRoute
{
public:
  SubCts107() : QuestRoute( 65630 )
  {
    step( 0, Trigger::Talk, 1006975, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1003282, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1005064, { dialogue( 4 ) } );
    awaitDuty( 3 );
    step( 4, Trigger::Talk, 1005064, { dialogue( 18 ) } );
    step( SeqFinish, Trigger::Talk, 1010359, { rewards( 25, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).restoreView();
  }
};

EXPOSE_SCRIPT( SubCts107 );
