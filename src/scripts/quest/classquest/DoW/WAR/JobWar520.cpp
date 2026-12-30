#include "quest/QuestRoute.h"

using namespace Sapphire;

// Duty and the Beast
class JobWar520 : public ScriptAPI::QuestRoute
{
public:
  JobWar520() : QuestRoute( 66122 )
  {
    step( 0, Trigger::Talk, 1013279, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014199, { prompt( 2 ) } ).challenge( 102 );
    step( SeqFinish, Trigger::Talk, 1013279, { rewards( 8 ) } );
  }
};

EXPOSE_SCRIPT( JobWar520 );
