#include "quest/QuestRoute.h"

using namespace Sapphire;

// The World of Darkness
class GaiUsd601 : public ScriptAPI::QuestRoute
{
public:
  GaiUsd601() : QuestRoute( 66030 )
  {
    step( 0, Trigger::Talk, 1006725, { prompt( 0 ), dialogue( 1, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 1, Trigger::Talk, 1011638, { dialogue( 2 ), dialogue( 3, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).restoreView();
    step( 2, Trigger::Talk, 1011640, { dialogue( 6, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    awaitDuty( 3 );
    step( 4, Trigger::Territory, 156, { dialogue( 8, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).restoreView();
    step( SeqFinish, Trigger::Talk, 1006725, { rewards( 9 ) } );
  }
};

EXPOSE_SCRIPT( GaiUsd601 );
