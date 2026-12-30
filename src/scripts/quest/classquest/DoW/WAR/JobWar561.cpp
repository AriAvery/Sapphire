#include "quest/QuestRoute.h"

using namespace Sapphire;

// How to Train Your Warrior
class JobWar561 : public ScriptAPI::QuestRoute
{
public:
  JobWar561() : QuestRoute( 67213 )
  {
    step( 0, Trigger::Talk, 1013282, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013279 );
    step( 2, Trigger::Talk, 1013339 );
    step( SeqFinish, Trigger::Talk, 1013279, { rewards( 14 ) } );
  }
};

EXPOSE_SCRIPT( JobWar561 );
