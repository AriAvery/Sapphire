#include "quest/QuestRoute.h"

using namespace Sapphire;

// And My Axe
class JobWar600 : public ScriptAPI::QuestRoute
{
public:
  JobWar600() : QuestRoute( 66137 )
  {
    step( 0, Trigger::Talk, 1013279, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1013316, { dialogue( 2 ) } );
    step( 2, Trigger::Emote, 1013316 ).when( 111 );
    step( 3, Trigger::Talk, 1006614 );
    step( 4, Trigger::Talk, 1013312, { prompt( 19 ) } ).challenge( 103 );
    step( SeqFinish, Trigger::Talk, 1013329, { rewards( 28 ) } );
  }
};

EXPOSE_SCRIPT( JobWar600 );
