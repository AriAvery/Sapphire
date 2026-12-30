#include "quest/QuestRoute.h"

using namespace Sapphire;

// Sanguine Dragoon
class JobDrg580 : public ScriptAPI::QuestRoute
{
public:
  JobDrg580() : QuestRoute( 67230 )
  {
    step( 0, Trigger::Talk, 1006748, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013471, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1013472 );
    step( 3, Trigger::Talk, 1013471 )
      .ambush( 1, { 5883365 } );
    step( 4, Trigger::Talk, 1013476 );
    step( SeqFinish, Trigger::Talk, 1006748, { rewards( 21 ) } );
  }
};

EXPOSE_SCRIPT( JobDrg580 );
