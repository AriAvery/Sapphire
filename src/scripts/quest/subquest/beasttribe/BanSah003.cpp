#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Scarlet Bloodletter
class BanSah003 : public ScriptAPI::QuestRoute
{
public:
  BanSah003() : QuestRoute( 66912 )
  {
    step( 0, Trigger::Talk, 1005937, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1005946, { dialogue( 2 ), dialogue( 3, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).travel( 138, 4629130 );
    step( 2, Trigger::Talk, 1008917, { dialogue( 5 ) } );
    step( 3, Trigger::Kill, 767 ).when( 2537 ).count( Counter::AL, 5 );
    step( 3, Trigger::Kill, 2832 ).when( 2538 ).count( Counter::AL, 5 );
    step( 4, Trigger::Talk, 1008917, { dialogue( 13 ), dialogue( 16, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).restoreView();
    step( 5, Trigger::Talk, 1008918, { dialogue( 17, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).give( Counter::BH, 1 );
    step( 2, Trigger::Talk, 1005946, { dialogue( 7 ), dialogue( 8, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).travel( 138, 4629130, true );
    step( 3, Trigger::Talk, 1005946, { dialogue( 11 ), dialogue( 12, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).travel( 138, 4629130, true );
    step( 4, Trigger::Talk, 1005946, { dialogue( 15 ), dialogue( 16, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).travel( 138, 4629130, true );
    step( SeqFinish, Trigger::Talk, 1005937, { prompt( 19 ), dialogue( 20, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ), rewards( 21 ) } );
  }
};

EXPOSE_SCRIPT( BanSah003 );
