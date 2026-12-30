#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Bear Necessity
class JobWar540 : public ScriptAPI::QuestRoute
{
public:
  JobWar540() : QuestRoute( 66124 )
  {
    step( 0, Trigger::Talk, 1013279, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1011919 ).count( Counter::AL, 3, 1 );
    step( 1, Trigger::Talk, 1011920 ).count( Counter::AL, 3, 2 );
    step( 1, Trigger::Talk, 1011921 ).count( Counter::AL, 3, 3 );
    step( 2, Trigger::Talk, 2005574 ).interact( 1 ).give( Counter::BH, 1 );
    step( 3, Trigger::UseItem, 2005573 )
      .ambush( 1, { 5871856 } );
    step( SeqFinish, Trigger::Talk, 1013279, { rewards( 23 ) } );
  }
};

EXPOSE_SCRIPT( JobWar540 );
