#include "quest/QuestRoute.h"

using namespace Sapphire;

// Absolution
class JobDrk600 : public ScriptAPI::QuestRoute
{
public:
  JobDrk600() : QuestRoute( 67600 )
  {
    step( 0, Trigger::Talk, 1013969, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013970, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1015052, { prompt( 4 ) } ).challenge( 139 );
    step( SeqFinish, Trigger::Talk, 1013969, { rewards( 10 ) } );
  }
};

EXPOSE_SCRIPT( JobDrk600 );
