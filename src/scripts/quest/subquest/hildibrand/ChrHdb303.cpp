#include "quest/QuestRoute.h"

using namespace Sapphire;

// Seeds of Rebellion
class ChrHdb303 : public ScriptAPI::QuestRoute
{
public:
  ChrHdb303() : QuestRoute( 66976 )
  {
    step( 0, Trigger::Talk, 1009331, { prompt( 0 ), dialogue( 1 ) } );
    step( 1, Trigger::Talk, 2004324, { dialogue( 5 ) } ).count( Counter::AH, 3, 1 ).interact( 7 );
    step( 1, Trigger::Talk, 2004325, { dialogue( 7 ) } ).count( Counter::AH, 3, 2 ).interact( 7 );
    step( 1, Trigger::Talk, 2004326, { dialogue( 9 ) } ).count( Counter::AH, 3, 3 ).interact( 7 );
    step( 2, Trigger::Fate, 336 ).give( Counter::BH, 1 );
    step( 2, Trigger::Talk, 1009335, { dialogue( 15 ) } ).withoutProgress();
    step( 3, Trigger::Talk, 1009319, { prompt( 16 ), dialogue( 17, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).restoreView();
    step( 4, Trigger::Talk, 1009336, { dialogue( 24, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( SeqFinish, Trigger::Talk, 1009337, { rewards( 25, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
  }
};

EXPOSE_SCRIPT( ChrHdb303 );
