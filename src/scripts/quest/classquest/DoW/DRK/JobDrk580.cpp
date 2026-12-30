#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Flame in the Abyss
class JobDrk580 : public ScriptAPI::QuestRoute
{
public:
  JobDrk580() : QuestRoute( 67599 )
  {
    step( 0, Trigger::Talk, 1013969, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1012076, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 2006346 ).interact( 1 ).count( Counter::AL, 4, 1 );
    step( 2, Trigger::Talk, 2006347 ).interact( 1 ).count( Counter::AL, 4, 2 );
    step( 2, Trigger::Talk, 2006348 ).interact( 1 ).count( Counter::AL, 4, 3 );
    step( 2, Trigger::Talk, 2006349 ).interact( 1 ).count( Counter::AL, 4, 4 );
    step( 3, Trigger::Talk, 1012076, { dialogue( 14 ) } );
    step( 4, Trigger::Talk, 2006350 ).interact( 1 )
      .ambush( 1, { 5931157, 5931158, 5931159 } ).countDefeats( Counter::AL, 0 );
    step( 5, Trigger::Talk, 1015049, { prompt( 35 ) } ).challenge( 147 );
    step( 6, Trigger::Talk, 1015050, { dialogue( 40 ) } );
    step( SeqFinish, Trigger::Talk, 1013969, { rewards( 44 ) } );
  }
};

EXPOSE_SCRIPT( JobDrk580 );
