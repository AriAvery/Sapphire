#include "quest/QuestRoute.h"

using namespace Sapphire;

// Taking the Fall
class JobMch580 : public ScriptAPI::QuestRoute
{
public:
  JobMch580() : QuestRoute( 67246 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014577, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 2006274 ).interact( 1 ).count( Counter::AL, 2, 1 )
      .ambush( 1, { 5921165, 5921166 } );
    step( 2, Trigger::Talk, 2006275 ).interact( 1 ).count( Counter::AL, 2, 2 )
      .ambush( 3, { 5921167, 5921168, 5937792 } );
    step( SeqFinish, Trigger::Talk, 1014577, { rewards( 24 ) } );
  }
};

EXPOSE_SCRIPT( JobMch580 );
