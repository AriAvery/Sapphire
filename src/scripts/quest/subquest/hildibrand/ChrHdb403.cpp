#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Trouble with Truffles
class ChrHdb403 : public ScriptAPI::QuestRoute
{
public:
  ChrHdb403() : QuestRoute( 65739 )
  {
    step( 0, Trigger::Talk, 1010290, { prompt( 0 ), dialogue( 1, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 1, Trigger::Talk, 1010169, { dialogue( 5, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).restoreView();
    step( 2, Trigger::Talk, 1010316, { dialogue( 9 ) } );
    step( 3, Trigger::Talk, 2004899 ).count( Counter::AL, 3, 1 ).interact( 1 ).collect( Counter::BH ).give( Counter::BH, 3 );
    step( 3, Trigger::Talk, 2004900 ).count( Counter::AL, 3, 2 ).interact( 1 ).collect( Counter::BH ).give( Counter::BH, 3 );
    step( 3, Trigger::Talk, 2004901 ).count( Counter::AL, 3, 3 ).interact( 1 ).collect( Counter::BH ).give( Counter::BH, 3 );
    step( 4, Trigger::Talk, 1010316, { prompt( 25 ), dialogue( 26 ) } ).give( Counter::BH, 1 );
    step( SeqFinish, Trigger::Talk, 1001679, { prompt( 32 ), rewards( 33, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
  }
};

EXPOSE_SCRIPT( ChrHdb403 );
