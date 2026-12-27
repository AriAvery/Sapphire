#include "quest/QuestRoute.h"

using namespace Sapphire;

// The Vital Title
class JobRel099 : public ScriptAPI::QuestRoute
{
public:
  JobRel099() : QuestRoute( 67823 )
  {
    step( 0, Trigger::Talk, 1008948, { prompt( 0 ), dialogue( 1, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 1, Trigger::Talk, 1003075, { dialogue( 2 ), dialogue( 3, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( SeqFinish, Trigger::Talk, 1008948, { rewards( 4 ) } );
  }
};

EXPOSE_SCRIPT( JobRel099 );
