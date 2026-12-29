#include "quest/QuestRoute.h"

using namespace Sapphire;

// Original Sins
class JobDrk560 : public ScriptAPI::QuestRoute
{
public:
  JobDrk560() : QuestRoute( 67598 )
  {
    step( 0, Trigger::Talk, 1013969, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1011935, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1015044 );
    step( 3, Trigger::Talk, 2006344 ).interact( 1 )
      .ambush( 1, { 5931063, 5931064, 5931065 } ).countDefeats( Counter::AL, 0 );
    step( 4, Trigger::Talk, 1011935 );
    step( 5, Trigger::Talk, 1015046 );
    step( SeqFinish, Trigger::Talk, 1013969, { rewards( 34 ) } );
  }
};

EXPOSE_SCRIPT( JobDrk560 );
