#include "quest/QuestRoute.h"

using namespace Sapphire;

// Ooh Rah
class JobSch560 : public ScriptAPI::QuestRoute
{
public:
  JobSch560() : QuestRoute( 67210 )
  {
    step( 0, Trigger::Talk, 1013135, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013138, { dialogue( 2 ) } );
    step( 2, Trigger::Say, 1013138 );
    step( 3, Trigger::Say, 1013138 );
    step( 4, Trigger::Emote, 1013139 ).when( 21 )
      .ambush( 1, { 5860329, 5860330, 5860331, 5860332, 5860333, 5860334, 5860335 } );
    step( SeqFinish, Trigger::Talk, 1013138, { rewards( 33 ) } );
  }
};

EXPOSE_SCRIPT( JobSch560 );
