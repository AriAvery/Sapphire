#include "quest/QuestRoute.h"

using namespace Sapphire;

// All According to Plan
class JobPld580 : public ScriptAPI::QuestRoute
{
public:
  JobPld580() : QuestRoute( 67572 )
  {
    step( 0, Trigger::Talk, 1014068, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014069, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1011233 );
    step( 3, Trigger::Talk, 1014073 );
    step( 4, Trigger::Talk, 1014075 );
    step( 5, Trigger::Range, 5900353 )
      .ambush( 1, { 5900355, 5900356 } ).countDefeats( Counter::AL, 0 );
    step( 6, Trigger::Range, 5900370 )
      .ambush( 1, { 5900367, 5900368 } ).countDefeats( Counter::AL, 0 );
    step( 7, Trigger::Talk, 1014088 );
    step( 8, Trigger::Talk, 1014089 );
    step( SeqFinish, Trigger::Talk, 1015055, { rewards( 54 ) } );
  }
};

EXPOSE_SCRIPT( JobPld580 );
