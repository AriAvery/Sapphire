#include "quest/QuestRoute.h"

using namespace Sapphire;

// False Friends
class JobSch540 : public ScriptAPI::QuestRoute
{
public:
  JobSch540() : QuestRoute( 67209 )
  {
    step( 0, Trigger::Talk, 1013135, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2005521 ).interact( 1 );
    step( 2, Trigger::Talk, 2005522 ).interact( 1 );
    step( 3, Trigger::Talk, 2005523 ).interact( 1 );
    step( 4, Trigger::Talk, 2005530 ).interact( 1 )
      .ambush( 1, { 5860203, 5860218 } ).countDefeats( Counter::AL, 0 );
    step( 5, Trigger::Talk, 2005531 ).interact( 1 );
    step( SeqFinish, Trigger::Talk, 1013135, { rewards( 35 ) } );
  }
};

EXPOSE_SCRIPT( JobSch540 );
