#include "quest/QuestRoute.h"

using namespace Sapphire;

// Mmmmmm, Soulglazed Relics
class JobRel007 : public ScriptAPI::QuestRoute
{
public:
  JobRel007() : QuestRoute( 65742 )
  {
    step( 0, Trigger::Talk, 1008948, { prompt( 0 ), dialogue( 1, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( 1, Trigger::Talk, 1003075, { dialogue( 2 ) } );
    step( 2, Trigger::Talk, 1008948, { dialogue( 4 ), dialogue( 5, FADE_OUT | CONDITION_CUTSCENE | HIDE_UI ) } );
    step( SeqFinish, Trigger::Talk, 1008948, { rewards( 7 ) } );
  }
};

EXPOSE_SCRIPT( JobRel007 );
