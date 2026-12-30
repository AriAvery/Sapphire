#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Wages of Mercy
class JobDrk501 : public ScriptAPI::QuestRoute
{
public:
  JobDrk501() : QuestRoute( 67595 )
  {
    step( 0, Trigger::Talk, 1014909, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1015030 )
      .ambush( 1, { 5930870, 5930871 } ).countDefeats( Counter::AL, 0 );
    step( 2, Trigger::Talk, 1015030 );
    step( SeqFinish, Trigger::Talk, 1013969, { rewards( 8 ) } );
  }
};

EXPOSE_SCRIPT( JobDrk501 );
