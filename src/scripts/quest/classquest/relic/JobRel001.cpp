#include "quest/QuestRoute.h"

using namespace Sapphire;

// Up in Arms
class JobRel001 : public ScriptAPI::QuestRoute
{
public:
  JobRel001() : QuestRoute( 66971 )
  {
    step( 0, Trigger::Talk, 1003075, { prompt( 0 ), dialogue( 1, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( SeqFinish, Trigger::Talk, 1008948, { dialogue( 2 ), rewards( 3, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
  }
};

EXPOSE_SCRIPT( JobRel001 );
