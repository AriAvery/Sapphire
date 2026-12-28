#include "quest/QuestRoute.h"

using namespace Sapphire;

// Levin an Impression
class GaiUse311 : public ScriptAPI::QuestRoute
{
public:
  GaiUse311() : QuestRoute( 66988 )
  {
    step( 0, Trigger::Talk, 1009119, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Range, 4841610, { dialogue( 6, HIDE_HOTBAR | CONDITION_CUTSCENE ) } ).restoreView();
    awaitDuty( 2 );
    step( 3, Trigger::Territory, 152, { dialogue( 11, HIDE_HOTBAR | CONDITION_CUTSCENE ) } );
    step( SeqFinish, Trigger::Talk, 1009097, { rewards( 12 ) } );
  }
};

EXPOSE_SCRIPT( GaiUse311 );
