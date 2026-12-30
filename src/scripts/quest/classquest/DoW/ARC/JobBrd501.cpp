#include "quest/QuestRoute.h"

using namespace Sapphire;

// On the Road Again
class JobBrd501 : public ScriptAPI::QuestRoute
{
public:
  JobBrd501() : QuestRoute( 67249 )
  {
    step( 0, Trigger::Talk, 1006750, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014202, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014203 );
    step( 3, Trigger::Talk, 1014203 );
    step( 4, Trigger::Talk, 1014207 )
      .ambush( 1, { 5909713, 5909714 } ).countDefeats( Counter::AL, 0 );
    step( 5, Trigger::Talk, 1014207 );
    step( 6, Trigger::Talk, 1014204 );
    step( 7, Trigger::Talk, 1014205 );
    step( SeqFinish, Trigger::Talk, 1014208, { rewards( 27 ) } );
  }
};

EXPOSE_SCRIPT( JobBrd501 );
