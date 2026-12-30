#include "quest/QuestRoute.h"

using namespace Sapphire;

// Heavensward
class HeaVna707 : public ScriptAPI::QuestRoute
{
public:
  HeaVna707() : QuestRoute( 67205 )
  {
    step( 0, Trigger::Talk, 1012848, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1012850, { dialogue( 2 ) } ).ambush( 1, { 5872412, 5872413, 5872415, 5872416, 5872417, 5872419 } ).countDefeats( Counter::AL, 0 );
    step( 2, Trigger::Talk, 1012850, { dialogue( 10 ) } );
    awaitDuty( 3 );
    step( 4, Trigger::Territory, 507, { dialogue( 12, HIDE_HOTBAR | CONDITION_CUTSCENE ), dialogue( 13 ) } );
    step( 4, Trigger::Talk, 2006458, { prompt( 15 ) } ).travel( 507, 5941504, true );
    awaitDuty( 5 );
    step( 6, Trigger::Territory, 433, { dialogue( 17, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( SeqFinish, Trigger::Talk, 1012857, { rewards( 19 ) } );
  }
};

EXPOSE_SCRIPT( HeaVna707 );
