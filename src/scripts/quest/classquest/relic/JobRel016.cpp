#include "quest/QuestRoute.h"

using namespace Sapphire;

// Rise and Shine
class JobRel016 : public ScriptAPI::QuestRoute
{
public:
  JobRel016() : QuestRoute( 66096 )
  {
    step( 0, Trigger::Talk, 1008948, { prompt( 0 ), dialogue( 1, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).give( Counter::BH, 1 );
    step( 1, Trigger::Talk, 1003075, { prompt( 2 ), dialogue( 3, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 2, Trigger::Talk, 1001304, { dialogue( 4 ) } );
    step( 3, Trigger::Talk, 1003075, { dialogue( 6 ), dialogue( 7, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } ).give( Counter::BH, 1 );
    step( SeqFinish, Trigger::Talk, 1011791, { prompt( 9 ), rewards( 10, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
  }
};

EXPOSE_SCRIPT( JobRel016 );
