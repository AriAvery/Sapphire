#include "quest/QuestRoute.h"

using namespace Sapphire;

// Friends Forever
class BanAll070 : public ScriptAPI::QuestRoute
{
public:
  BanAll070() : QuestRoute( 67009 )
  {
    step( 0, Trigger::Talk, 1005553, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 1005552, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1009192, { dialogue( 4 ) } );
    step( 3, Trigger::Talk, 1009166, { dialogue( 8 ) } );
    step( 4, Trigger::Talk, 1001353, { dialogue( 10 ) } );
    step( 5, Trigger::Talk, 1009167, { dialogue( 12 ) } ).count( Counter::CH, 1 ).give( Counter::BH, 1 );
    step( 5, Trigger::Talk, 1009168, { dialogue( 15 ) } ).count( Counter::AL, 1 ).give( Counter::BH, 1 );
    step( 5, Trigger::Talk, 1009169, { dialogue( 17 ) } ).count( Counter::BH, 1 ).give( Counter::BH, 1 );
    step( 5, Trigger::Talk, 1009170, { dialogue( 19 ) } ).count( Counter::BL, 1 ).give( Counter::BH, 1 );
    step( 6, Trigger::Talk, 1009166, { dialogue( 22 ) } ).give( Counter::BH, 1 ).give( Counter::BL, 1 );
    step( 7, Trigger::Talk, 1009170, { prompt( 28 ), dialogue( 29 ), dialogue( 30, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).give( Counter::BH, 1 );
    step( 8, Trigger::Talk, 1009194, { dialogue( 31 ), dialogue( 35, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).give( Counter::BH, 1 ).restoreView();
    step( 9, Trigger::UseItem, 2004283, { dialogue( 49 ), dialogue( 50, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).ambush( 1, { 4755028, 4755106 } ).guardedBy( 4755024 );
    step( 10, Trigger::Talk, 1009195, { dialogue( 64 ) } );
    step( SeqFinish, Trigger::Talk, 1009166, { dialogue( 67 ), rewards( 68 ) } );
  }
};

EXPOSE_SCRIPT( BanAll070 );
