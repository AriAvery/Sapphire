#include "quest/QuestRoute.h"

using namespace Sapphire;

// Days of Azure
class JobDrg520 : public ScriptAPI::QuestRoute
{
public:
  JobDrg520() : QuestRoute( 67226 )
  {
    step( 0, Trigger::Talk, 1006748, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013441 )
      .ambush( 1, { 5882910, 5912433, 5912434 } ).countDefeats( Counter::AL, 0 );
    step( 2, Trigger::Talk, 1013441 );
    step( 3, Trigger::Talk, 2006182 ).interact( 1 )
      .ambush( 1, { 5882914 } );
    step( SeqFinish, Trigger::Talk, 1013445, { rewards( 25 ) } );
  }
};

EXPOSE_SCRIPT( JobDrg520 );
