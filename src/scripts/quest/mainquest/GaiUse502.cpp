#include "quest/QuestRoute.h"

using namespace Sapphire;

// Bait and Switch
class GaiUse502 : public ScriptAPI::QuestRoute
{
public:
  GaiUse502() : QuestRoute( 65900 )
  {
    step( 0, Trigger::Talk, 1010845, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1010846, { dialogue( 3 ) } );
    step( 2, Trigger::Talk, 1010847, { dialogue( 4 ) } ).ambush( 1, { 5589283, 5589284, 5589285, 5589286 } );
    step( 3, Trigger::Talk, 2005112, { dialogue( 11, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).interact( 12 );
    step( SeqFinish, Trigger::Talk, 1010849, { rewards( 12 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse502 );
