#include "quest/QuestRoute.h"

using namespace Sapphire;

// Dragoon's Errand
class JobDrg560 : public ScriptAPI::QuestRoute
{
public:
  JobDrg560() : QuestRoute( 67229 )
  {
    step( 0, Trigger::Talk, 1006748, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013467, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1013466 )
      .ambush( 1, { 5883288, 5883289 } ).countDefeats( Counter::AL, 0 );
    step( 3, Trigger::Talk, 1012163 );
    step( SeqFinish, Trigger::Talk, 1013470, { rewards( 29 ) } );
  }
};

EXPOSE_SCRIPT( JobDrg560 );
