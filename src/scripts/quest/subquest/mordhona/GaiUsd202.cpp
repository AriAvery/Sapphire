#include "quest/QuestRoute.h"

using namespace Sapphire;

// Sanding It Down
class GaiUsd202 : public ScriptAPI::QuestRoute
{
public:
  GaiUsd202() : QuestRoute( 66736 )
  {
    step( 0, Trigger::Talk, 1006725, { prompt( 0 ), dialogue( 1 ) } ).give( Counter::BL, 1 );
    step( 1, Trigger::Talk, 1004093, { prompt( 2 ), dialogue( 3, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).give( Counter::BH, 1 ).restoreView();
    step( 2, Trigger::Talk, 1007755, { dialogue( 4 ) } ).give( Counter::BH, 1 );
    step( 3, Trigger::Talk, 1007756, { dialogue( 5 ) } ).give( Counter::BH, 1 );
    step( 4, Trigger::Talk, 1007759, { dialogue( 10, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).interact( 35 ).give( Counter::BH, 1 );
    step( 5, Trigger::Talk, 2002892 ).interact( 17 ).give( Counter::BH, 1 ).give( Counter::BL, 1 );
    step( 6, Trigger::Talk, 1007759, { prompt( 17 ), dialogue( 18 ) } ).give( Counter::BH, 1 ).give( Counter::BL, 1 );
    step( SeqFinish, Trigger::Talk, 1006725, { prompt( 19 ), rewards( 20, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
  }
};

EXPOSE_SCRIPT( GaiUsd202 );
