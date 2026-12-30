#include "quest/QuestRoute.h"

using namespace Sapphire;

// Ancient Ways, Timeless Wants
class GaiUse610 : public ScriptAPI::QuestRoute
{
public:
  GaiUse610() : QuestRoute( 65958 )
  {
    step( 0, Trigger::Talk, 1011020, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1010982, { dialogue( 3 ) } );
    step( 2, Trigger::Talk, 1010983, { dialogue( 4 ) } );
    step( 3, Trigger::Talk, 2005064 ).interact( 56 ).ambush( 1, { 5584488 } );
    step( 4, Trigger::Talk, 1010983, { dialogue( 10, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( SeqFinish, Trigger::Talk, 1010897, { rewards( 11 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse610 );
