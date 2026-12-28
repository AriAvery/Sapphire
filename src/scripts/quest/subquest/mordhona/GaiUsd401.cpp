#include "quest/QuestRoute.h"

using namespace Sapphire;

// Syrcus Tower
class GaiUsd401 : public ScriptAPI::QuestRoute
{
public:
  GaiUsd401() : QuestRoute( 67010 )
  {
    step( 0, Trigger::Talk, 1006725, { prompt( 0 ), dialogue( 1, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 1, Trigger::Talk, 1009372, { dialogue( 2 ), dialogue( 3, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).restoreView();
    step( 2, Trigger::Talk, 1009374, { dialogue( 5 ), dialogue( 6, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 3, Trigger::Talk, 1009376, { dialogue( 13, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    awaitDuty( 4 );
    step( 5, Trigger::Territory, 156, { dialogue( 25, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).restoreView();
    step( SeqFinish, Trigger::Talk, 1006725, { rewards( 26, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
  }
};

EXPOSE_SCRIPT( GaiUsd401 );
