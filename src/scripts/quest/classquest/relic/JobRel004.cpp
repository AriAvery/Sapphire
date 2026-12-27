#include "quest/QuestRoute.h"

using namespace Sapphire;

// Star Light, Star Bright
class JobRel004 : public ScriptAPI::QuestRoute
{
public:
  JobRel004() : QuestRoute( 67000 )
  {
    step( 0, Trigger::Talk, 1009151, { prompt( 0 ), dialogue( 1 ) } );
    step( SeqFinish, Trigger::Talk, 1008948, { dialogue( 2 ), rewards( 3, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
  }
};

EXPOSE_SCRIPT( JobRel004 );
