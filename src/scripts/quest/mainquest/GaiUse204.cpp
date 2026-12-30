#include "quest/QuestRoute.h"

using namespace Sapphire;

// Promises to Keep
class GaiUse204 : public ScriptAPI::QuestRoute
{
public:
  GaiUse204() : QuestRoute( 66884 )
  {
    step( 0, Trigger::Talk, 1008616, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1008700, { dialogue( 7 ) } );
    step( 2, Trigger::Talk, 1008623, { dialogue( 13, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 3, Trigger::Talk, 1003889, { dialogue( 14 ) } );
    step( 4, Trigger::Talk, 1008624, { dialogue( 16 ) } );
    step( 5, Trigger::Emote, 1008624, { dialogue( 19 ) } ).when( 23 );
    step( 6, Trigger::Talk, 1008625, { dialogue( 22 ) } ).ambush( 1, { 4630002, 4630003, 4630004 } );
    step( 7, Trigger::Talk, 1008625, { dialogue( 26 ) } );
    step( 8, Trigger::Talk, 1008624, { prompt( 30 ), dialogue( 31 ) } );
    step( 9, Trigger::Talk, 1003889, { dialogue( 33 ) } );
    step( SeqFinish, Trigger::Talk, 1008623, { rewards( 35 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse204 );
