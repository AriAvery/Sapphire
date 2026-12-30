#include "quest/QuestRoute.h"

using namespace Sapphire;

// Declaration of Blood
class JobDrk450 : public ScriptAPI::QuestRoute
{
public:
  JobDrk450() : QuestRoute( 67593 )
  {
    step( 0, Trigger::Talk, 1014890, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014897, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014899, { prompt( 4 ) } ).challenge( 137 );
    step( 3, Trigger::Talk, 1014900, { dialogue( 9 ) } );
    step( 4, Trigger::Talk, 1014898, { dialogue( 13 ) } );
    step( 5, Trigger::Talk, 1014901, { dialogue( 16 ) } );
    step( SeqFinish, Trigger::Talk, 1014901, { rewards( 23 ) } );
  }
};

EXPOSE_SCRIPT( JobDrk450 );
