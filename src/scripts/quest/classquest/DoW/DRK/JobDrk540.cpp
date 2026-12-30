#include "quest/QuestRoute.h"

using namespace Sapphire;

// Kindred Spirits
class JobDrk540 : public ScriptAPI::QuestRoute
{
public:
  JobDrk540() : QuestRoute( 67597 )
  {
    step( 0, Trigger::Talk, 1013969, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1015038, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1015039, { prompt( 6 ) } ).challenge( 138 );
    step( 3, Trigger::Talk, 1015040 );
    step( 4, Trigger::Talk, 1000692 );
    step( 5, Trigger::Talk, 1015043 );
    step( 6, Trigger::Talk, 1015432 );
    step( 7, Trigger::Talk, 1015066 );
    step( SeqFinish, Trigger::Talk, 1013969, { rewards( 31 ) } );
  }
};

EXPOSE_SCRIPT( JobDrk540 );
