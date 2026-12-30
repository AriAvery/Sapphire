#include "quest/QuestRoute.h"

using namespace Sapphire;

// In Her Defense
class JobNin600 : public ScriptAPI::QuestRoute
{
public:
  JobNin600() : QuestRoute( 67224 )
  {
    step( 0, Trigger::Talk, 1010139, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Emote, 2005940 ).when( 13 ).count( Counter::AL, 2, 1 )
      .ambush( 1, { 5895706, 5895707, 5895708 } );
    step( 1, Trigger::Emote, 2005941 ).when( 13 ).count( Counter::AL, 2, 2 )
      .ambush( 4, { 5917171, 5917173, 5917174 } );
    step( 2, Trigger::Talk, 1010139, { dialogue( 19 ) } );
    step( 3, Trigger::Talk, 1013916, { dialogue( 21 ) } );
    step( 4, Trigger::Talk, 2005942 ).interact( 10 );
    step( 5, Trigger::Talk, 1013920, { prompt( 37 ) } ).challenge( 131 );
    step( 6, Trigger::Talk, 1013920, { dialogue( 36 ) } );
    step( SeqFinish, Trigger::Talk, 1010139, { rewards( 40 ) } );
  }
};

EXPOSE_SCRIPT( JobNin600 );
