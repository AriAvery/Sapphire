#include "quest/QuestRoute.h"

using namespace Sapphire;

// Unseen
class JobSch580 : public ScriptAPI::QuestRoute
{
public:
  JobSch580() : QuestRoute( 67211 )
  {
    step( 0, Trigger::Talk, 1013135, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1002279 );
    step( 2, Trigger::Talk, 1011231 );
    step( 3, Trigger::Talk, 1011234 );
    step( 4, Trigger::Talk, 2005525 ).interact( 1 )
      .ambush( 1, { 5860432 } );
    step( SeqFinish, Trigger::Talk, 1013135, { rewards( 26 ) } );
  }
};

EXPOSE_SCRIPT( JobSch580 );
