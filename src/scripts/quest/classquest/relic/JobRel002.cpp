#include "quest/QuestRoute.h"

using namespace Sapphire;

// Trials of the Braves
class JobRel002 : public ScriptAPI::QuestRoute
{
public:
  JobRel002() : QuestRoute( 66972 )
  {
    step( 0, Trigger::Talk, 1008948, { prompt( 0 ), dialogue( 1, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 1, Trigger::Talk, 1001304, { dialogue( 2 ) } );
    step( SeqFinish, Trigger::Talk, 1006976, { dialogue( 3 ), rewards( 4, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
  }
};

EXPOSE_SCRIPT( JobRel002 );
