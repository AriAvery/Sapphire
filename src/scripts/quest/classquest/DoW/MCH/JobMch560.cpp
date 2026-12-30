#include "quest/QuestRoute.h"

using namespace Sapphire;

// Wheels of Justice
class JobMch560 : public ScriptAPI::QuestRoute
{
public:
  JobMch560() : QuestRoute( 67244 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014577, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014822 );
    step( 3, Trigger::Talk, 1014577 );
    step( 4, Trigger::Talk, 1014823 );
    step( 5, Trigger::Talk, 1014825 )
      .ambush( 1, { 5921157, 5921158, 5921159 } ).countDefeats( Counter::AL, 0 );
    step( 6, Trigger::Talk, 1014829 );
    step( SeqFinish, Trigger::Talk, 1014577, { rewards( 23 ) } );
  }
};

EXPOSE_SCRIPT( JobMch560 );
