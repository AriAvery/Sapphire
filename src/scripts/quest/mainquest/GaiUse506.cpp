#include "quest/QuestRoute.h"

using namespace Sapphire;

// On the Counteroffensive
class GaiUse506 : public ScriptAPI::QuestRoute
{
public:
  GaiUse506() : QuestRoute( 65904 )
  {
    step( 0, Trigger::Talk, 1006646, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1010924, { dialogue( 9, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 2, Trigger::Talk, 1010867, { dialogue( 17 ) } );
    step( 3, Trigger::Range, 5584274 ).ambush( 1, { 5589314, 5589315, 5589318 } );
    step( 4, Trigger::Range, 5584276 ).ambush( 1, { 5589325, 5589332, 5654263 } );
    step( 5, Trigger::Talk, 1010876, { dialogue( 33 ) } );
    step( SeqFinish, Trigger::Talk, 1006646, { rewards( 37 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse506 );
