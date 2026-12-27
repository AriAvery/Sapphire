#include "quest/QuestRoute.h"

using namespace Sapphire;

// Wherefore Art Thou, Zodiac
class JobRel010 : public ScriptAPI::QuestRoute
{
public:
  JobRel010() : QuestRoute( 65892 )
  {
    step( 0, Trigger::Talk, 1008948, { prompt( 0 ), dialogue( 1, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 1, Trigger::Talk, 1003075, { dialogue( 2 ) } );
    step( SeqFinish, Trigger::Talk, 1008948, { dialogue( 4 ), rewards( 5, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
  }
};

EXPOSE_SCRIPT( JobRel010 );
