#include "quest/QuestRoute.h"

using namespace Sapphire;

// No-good Zo Ga's Ambition
class BanKob003 : public ScriptAPI::QuestRoute
{
public:
  BanKob003() : QuestRoute( 66858 )
  {
    step( 0, Trigger::Talk, 1005927, { prompt( 0 ), dialogue( 1, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 1, Trigger::Talk, 1007936, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1005927, { dialogue( 13 ) } );
    step( 3, Trigger::Talk, 1005932, { dialogue( 24 ) } );
    step( 4, Trigger::Talk, 1005960, { dialogue( 26 ) } ).restoreView();
    step( 5, Trigger::Talk, 1007937, { dialogue( 29 ) } );
    step( 6, Trigger::Talk, 2003719, { dialogue( 34 ) } ).interact( 28 ).ambush( 1, { 4676671, 4676672 } );
    step( 7, Trigger::Talk, 1007937, { dialogue( 43 ) } ).give( Counter::BH, 1 );
    step( 8, Trigger::Talk, 2003720, { dialogue( 47, NONE ) } ).withoutProgress();
    step( 8, Trigger::UseItem, 2003720, { dialogue( 48 ) } );
    step( 9, Trigger::Talk, 1008883, { dialogue( 53 ) } );
    step( SeqFinish, Trigger::Talk, 1005927, { rewards( 59, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
  }
};

EXPOSE_SCRIPT( BanKob003 );
