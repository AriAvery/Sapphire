#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Light of Hope
class GaiUsd602 : public ScriptAPI::QuestRoute
{
public:
  GaiUsd602() : QuestRoute( 66031 )
  {
    step( 0, Trigger::Talk, 1006725, { prompt( 0 ), dialogue( 1 ), dialogue( 2, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 1, Trigger::Talk, 1011641, { dialogue( 3 ), dialogue( 4, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).restoreView();
    step( SeqFinish, Trigger::Talk, 1006725, { rewards( 6 ) } );
  }
};

EXPOSE_SCRIPT( GaiUsd602 );
