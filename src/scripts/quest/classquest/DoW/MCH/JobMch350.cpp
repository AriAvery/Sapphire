#include "quest/QuestRoute.h"

using namespace Sapphire;

// Always the Last Place You Look
class JobMch350 : public ScriptAPI::QuestRoute
{
public:
  JobMch350() : QuestRoute( 67234 )
  {
    step( 0, Trigger::Talk, 1014577, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014745, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1014748 )
      .ambush( 1, { 5920724, 5920725 } ).countDefeats( Counter::AL, 0 );
    step( 3, Trigger::Talk, 1014749 )
      .ambush( 1, { 5920726, 5920727, 5920728 } ).countDefeats( Counter::AL, 0 );
    step( 4, Trigger::Talk, 1014745 );
    step( 5, Trigger::Talk, 1014745 );
    step( 6, Trigger::Talk, 1014748 );
    step( SeqFinish, Trigger::Talk, 1014577, { rewards( 33 ) } );
  }
};

EXPOSE_SCRIPT( JobMch350 );
