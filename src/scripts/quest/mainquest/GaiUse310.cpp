#include "quest/QuestRoute.h"

using namespace Sapphire;

// True to Form
class GaiUse310 : public ScriptAPI::QuestRoute
{
public:
  GaiUse310() : QuestRoute( 66987 )
  {
    step( 0, Trigger::Talk, 1009414, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1009118, { dialogue( 3 ) } );
    step( 2, Trigger::Talk, 1009117, { dialogue( 8 ) } );
    step( 3, Trigger::Talk, 1009118, { dialogue( 13 ) } ).withoutProgress();
    step( 3, Trigger::UseItem, 1009118, { dialogue( 14 ), dialogue( 15, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 4, Trigger::Range, 4868023 ).ambush( 1, { 4868024 } );
    step( 5, Trigger::Talk, 1009123, { dialogue( 29 ) } );
    step( SeqFinish, Trigger::Talk, 1009119, { rewards( 35 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse310 );
