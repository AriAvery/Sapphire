#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Voice in the Abyss
class JobDrk350 : public ScriptAPI::QuestRoute
{
public:
  JobDrk350() : QuestRoute( 67591 )
  {
    step( 0, Trigger::Talk, 1014890, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1014891, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1006215 );
    step( 3, Trigger::Talk, 1014892 ).give( Counter::BH, 1 );
    step( 4, Trigger::UseItem, 2006291 );
    step( 5, Trigger::Talk, 2006293 ).interact( 10 )
      .ambush( 1, { 5923008 } );
    step( 6, Trigger::Talk, 1014892 );
    step( 7, Trigger::Talk, 1014893 );
    step( SeqFinish, Trigger::Talk, 1014893, { rewards( 24 ) } );
  }
};

EXPOSE_SCRIPT( JobDrk350 );
