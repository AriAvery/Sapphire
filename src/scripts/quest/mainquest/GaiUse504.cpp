#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Rising Chorus
class GaiUse504 : public ScriptAPI::QuestRoute
{
public:
  GaiUse504() : QuestRoute( 65902 )
  {
    step( 0, Trigger::Talk, 1010891, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1008969, { dialogue( 5, HIDE_HOTBAR | CONDITION_CUTSCENE ), dialogue( 6, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( 2, Trigger::Talk, 1010881, { dialogue( 11 ) } );
    awaitDuty( 3 );
    step( 4, Trigger::Territory, 156, { dialogue( 19, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
    step( 5, Trigger::Talk, 1010881, { dialogue( 21 ) } );
    step( 6, Trigger::Talk, 1010857, { dialogue( 26, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
    step( SeqFinish, Trigger::Talk, 1010858, { rewards( 32 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse504 );
