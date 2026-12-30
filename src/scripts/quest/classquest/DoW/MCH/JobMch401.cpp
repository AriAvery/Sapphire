#include "quest/QuestRoute.h"

using namespace Sapphire;

// Securing the Locks
class JobMch401 : public ScriptAPI::QuestRoute
{
public:
  JobMch401() : QuestRoute( 67236 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014750, { dialogue( 2 ) } );
    step( 2, Trigger::Hit, 1014752 ).when( 2872 ).count( Counter::AL, 3, 1 );
    step( 2, Trigger::Hit, 1014753 ).when( 2872 ).count( Counter::AL, 3, 2 );
    step( 2, Trigger::Hit, 1014754 ).when( 2872 ).count( Counter::AL, 3, 3 );
    step( 3, Trigger::Talk, 1014577, { dialogue( 16 ) } );
    step( 4, Trigger::Talk, 1014760, { dialogue( 17 ) } );
    step( 5, Trigger::Talk, 1014762, { prompt( 20 ) } ).challenge( 128 );
    step( 6, Trigger::Talk, 1014762, { dialogue( 30 ) } );
    step( SeqFinish, Trigger::Talk, 1014577, { rewards( 35 ) } );
  }
};

EXPOSE_SCRIPT( JobMch401 );
