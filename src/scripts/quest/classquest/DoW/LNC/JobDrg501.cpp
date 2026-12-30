#include "quest/QuestRoute.h"

using namespace Sapphire;

// Sky's the Limit
class JobDrg501 : public ScriptAPI::QuestRoute
{
public:
  JobDrg501() : QuestRoute( 67225 )
  {
    step( 0, Trigger::Talk, 1006748, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013437 )
      .ambush( 1, { 5882857 } );
    step( SeqFinish, Trigger::Talk, 1006748, { rewards( 11 ) } );
  }
};

EXPOSE_SCRIPT( JobDrg501 );
