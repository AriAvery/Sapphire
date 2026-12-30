#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Paladin Who Cried Wolf
class JobPld520 : public ScriptAPI::QuestRoute
{
public:
  JobPld520() : QuestRoute( 67569 )
  {
    step( 0, Trigger::Talk, 1003995, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1011233 ).count( Counter::AL, 3, 1 );
    step( 1, Trigger::Talk, 1011235 ).count( Counter::AL, 3, 2 );
    step( 1, Trigger::Talk, 1011237 ).count( Counter::AL, 3, 3 );
    step( 2, Trigger::Talk, 1014052 );
    step( 3, Trigger::Talk, 1014053 )
      .ambush( 1, { 5900161, 5900162, 5900164 } ).countDefeats( Counter::AL, 0 );
    step( SeqFinish, Trigger::Talk, 1014054, { rewards( 24 ) } );
  }
};

EXPOSE_SCRIPT( JobPld520 );
